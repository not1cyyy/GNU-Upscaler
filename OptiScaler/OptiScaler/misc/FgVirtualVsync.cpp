#include "pch.h"
#include "FgVirtualVsync.h"

#include "Config.h"
#include "FrameLimit.h"
#include "State.h"
#include "Util.h"
#include <framegen/IFGFeature.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <mutex>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#define FGVV_CPU_PAUSE() _mm_pause()
#else
#define FGVV_CPU_PAUSE() YieldProcessor()
#endif

typedef NTSTATUS(NTAPI* PFN_NtWaitForSingleObject)(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout);

namespace
{
constexpr size_t kBatchRingSize = 16;
constexpr size_t kBatchRingMask = kBatchRingSize - 1;
constexpr int64_t kMinBusywaitFloorNs = 35'000;
constexpr int64_t kMaxBusywaitFloorNs = 100'000;
constexpr int64_t kKernelSleepMinSliceNs = 120'000;
constexpr uint64_t kStaleBatchGapNs = 500'000'000ULL;
constexpr uint64_t kScanoutFreshWindowNs = 1'000'000'000ULL;

struct FgBatchDesc
{
    uint64_t batchId = 0;
    uint64_t submitNs = 0;
    uint64_t baseIntervalNs = 0;
    uint32_t mult = 0;
    std::atomic<uint32_t> actualFrames { 0 };
    float capFps = 0.0f;
    bool active = false;
};

struct BatchCopy
{
    uint64_t batchId = 0;
    uint64_t submitNs = 0;
    uint64_t baseIntervalNs = 0;
    uint32_t mult = 0;
    uint32_t actualFrames = 0;
    float capFps = 0.0f;
    bool active = false;
};

// SPSC batch descriptor ring written by game thread, read by presenter thread
std::array<FgBatchDesc, kBatchRingSize> g_batchRing {};

// Game-thread cache line (producer)
alignas(64) std::atomic<uint64_t> g_gameBatchSeq { 0 };
std::atomic<DWORD> g_gameThreadId { 0 };
std::atomic<uint64_t> g_pendingGameWaitNs { 0 };
std::atomic<bool> g_gameHasActiveBatch { false };

// Presenter-thread cache line (consumer)
alignas(64) std::atomic<uint64_t> g_presenterBatchSeq { 0 };
std::atomic<bool> g_presenterSleeping { false };
std::atomic<bool> g_vulkanOutputOwned { false };
std::atomic<int64_t> g_staggerOvershootEmaNs { 80'000 };

// Control & state visibility cache line
alignas(64) std::atomic<bool> g_fgSubframeActive { false };
std::atomic<bool> g_hwScheduledActive { false };
std::atomic<bool> g_cappedPacingActive { false };
std::atomic<bool> g_shuttingDown { false };
std::atomic<uint32_t> g_liveMultiplier { 0 };

// Leaf lock: game thread producer state (never acquires presenter or telemetry locks)
std::mutex g_gameMutex;
struct GameEstimatorState
{
    uint64_t lastGamePresentNs = 0;
    std::array<uint64_t, 16> recentBaseNs {};
    size_t recentHead = 0;
    size_t recentCount = 0;
    float lastCapFps = 0.0f;
} g_game;

uint64_t ComputeFastBaseIntervalNs(const GameEstimatorState& g)
{
    if (g.recentCount < 4)
        return 0ULL;

    uint64_t sorted[16] {};
    for (size_t i = 0; i < g.recentCount; ++i)
        sorted[i] = g.recentBaseNs[i];

    std::sort(sorted, sorted + g.recentCount);
    // 35th percentile tracks true unstalled render cadence without ratcheting upward on stalls
    return sorted[((g.recentCount - 1) * 35) / 100];
}

// Leaf lock: presenter thread consumer/PI state (never acquires FrameLimit or telemetry locks)
std::mutex g_presenterMutex;
struct PresenterState
{
    uint64_t currentBatchId = 0;
    uint32_t currentBatchExpected = 0;
    uint32_t currentBatchDone = 0;
    uint32_t activeMult = 0;
    uint64_t nextTargetNs = 0;
    uint64_t batchDeadlineEndNs = 0;
    uint64_t lastOutputEdgeNs = 0;
    uint64_t lastBatchFinalEdgeNs = 0;
    uint64_t lastScheduledTargetNs = 0;
    uint64_t currentStepNs = 0;
    uint64_t lastStepNs = 0;
    double idealStepNs = 0.0;
    double phaseCorrNs = 0.0;
    float lastCapFps = 0.0f;
    bool lastFromVulkan = false;
    bool lastBatchHadHwScheduled = false;
    bool curBatchUsedHwSchedule = false;
    bool currentBatchCapped = false;
} g_pres;

// Leaf lock: honest telemetry rings (never acquires any other lock)
std::mutex g_telemetryMutex;
struct TelemetryState
{
    std::array<float, 120> postFrameTimesMs {};
    size_t postHead = 0;
    size_t postCount = 0;
    uint64_t lastPostEdgeNs = 0;

    std::array<float, 120> scanoutFrameTimesMs {};
    size_t scanoutHead = 0;
    size_t scanoutCount = 0;
    uint64_t lastScanoutQpcNs = 0;
    uint64_t lastScanoutSampleWallNs = 0;
} g_telemetry;

HANDLE GetFgWakeEvent()
{
    static HANDLE s_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return s_event;
}

inline int64_t ComputeSleepTailNs(int64_t overshootReserve)
{
    const int64_t adaptiveFloor = std::clamp<int64_t>(overshootReserve, kMinBusywaitFloorNs, kMaxBusywaitFloorNs);
    return adaptiveFloor + overshootReserve;
}

void UpdateStaggerOvershootEma(int64_t requestedSleepNs, int64_t actualSleepNs)
{
    const int64_t sampleOvershoot =
        (actualSleepNs > requestedSleepNs)
            ? std::clamp<int64_t>(actualSleepNs - requestedSleepNs, 0, 1'500'000)
            : 0;
    int64_t cur = g_staggerOvershootEmaNs.load(std::memory_order_relaxed);
    const int64_t next = std::clamp<int64_t>(
        (sampleOvershoot > cur) ? ((cur * 3 + sampleOvershoot) / 4) : ((cur * 19 + sampleOvershoot) / 20),
        20'000, 350'000);
    g_staggerOvershootEmaNs.store(next, std::memory_order_relaxed);
}

void PushFrameTimeMs(std::array<float, 120>& ring, size_t& head, size_t& count, uint64_t prevNs, uint64_t curNs)
{
    if (prevNs == 0 || curNs <= prevNs)
        return;

    const float frameMs = static_cast<float>(curNs - prevNs) / 1e6f;
    if (frameMs > 0.05f && frameMs < 1000.0f)
    {
        ring[head] = frameMs;
        head = (head + 1) % ring.size();
        count = std::min(count + 1, ring.size());
    }
}

void CopyRingFrameTimes(const std::array<float, 120>& ring, size_t head, size_t count, float* outMs, int maxCount,
                        int& outCount, float& outMinMs, float& outMaxMs)
{
    const size_t available = std::min(count, static_cast<size_t>(maxCount));
    if (available == 0)
        return;

    const size_t cap = ring.size();
    const size_t start = (head + cap - available) % cap;

    float minV = FLT_MAX;
    float maxV = 0.0f;
    for (size_t i = 0; i < available; ++i)
    {
        const float v = ring[(start + i) % cap];
        outMs[i] = v;
        minV = std::min(minV, v);
        maxV = std::max(maxV, v);
    }

    outCount = static_cast<int>(available);
    outMinMs = minV;
    outMaxMs = maxV;
}

void ClearTelemetryRings()
{
    std::scoped_lock lock(g_telemetryMutex);
    g_telemetry = {};
}

bool ReadBatchSlot(uint64_t seq, BatchCopy& out)
{
    if (seq == 0)
        return false;

    const auto& slot = g_batchRing[seq & kBatchRingMask];
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint64_t idBefore = slot.batchId;
    if (idBefore != seq)
        return false;

    out.batchId = idBefore;
    out.submitNs = slot.submitNs;
    out.baseIntervalNs = slot.baseIntervalNs;
    out.mult = slot.mult;
    out.actualFrames = slot.actualFrames.load(std::memory_order_acquire);
    out.capFps = slot.capFps;
    out.active = slot.active;

    std::atomic_thread_fence(std::memory_order_acquire);
    return slot.batchId == seq;
}

void ResetPresenterPacingLocked(bool clearTelemetry)
{
    g_pres.currentBatchId = 0;
    g_pres.currentBatchExpected = 0;
    g_pres.currentBatchDone = 0;
    g_pres.activeMult = 0;
    g_pres.nextTargetNs = 0;
    g_pres.batchDeadlineEndNs = 0;
    g_pres.lastOutputEdgeNs = 0;
    g_pres.lastBatchFinalEdgeNs = 0;
    g_pres.lastScheduledTargetNs = 0;
    g_pres.currentStepNs = 0;
    g_pres.lastStepNs = 0;
    g_pres.idealStepNs = 0.0;
    g_pres.phaseCorrNs = 0.0;
    g_pres.lastCapFps = 0.0f;
    g_pres.lastBatchHadHwScheduled = false;
    g_pres.curBatchUsedHwSchedule = false;
    g_pres.currentBatchCapped = false;

    g_liveMultiplier.store(0, std::memory_order_relaxed);
    g_hwScheduledActive.store(false, std::memory_order_release);
    g_cappedPacingActive.store(false, std::memory_order_release);

    if (g_fgSubframeActive.exchange(false, std::memory_order_release))
    {
        if (HANDLE ev = GetFgWakeEvent())
            SetEvent(ev);
    }

    if (clearTelemetry)
        ClearTelemetryRings();
}

void EvaluateGameEligibility(bool& outEligible, uint32_t& outMult)
{
    outEligible = false;
    outMult = 0;

    const int mode = std::clamp(Config::Instance()->FramerateLimitFgSubframeMode.value_or_default(), 0, 2);
    if (mode == 0)
        return;

    auto& state = State::Instance();
    const FGOutput fgOut = state.activeFgOutput;
    if (fgOut != FGOutput::XeFG && fgOut != FGOutput::FSRFG && fgOut != FGOutput::DLSSG)
        return;

    auto fg = state.CurrentFG();
    if (fg == nullptr || !fg->IsActive() || fg->IsPaused())
        return;

    outMult = static_cast<uint32_t>(fg->GetInterpolatedFrameCount()) + 1u;
    if (outMult < 2u)
        return;

    if (mode == 1)
    {
        outEligible = (outMult >= 3u);
        return;
    }

    // Mode 2 (2x+): safe for FSR-FG too because zero double-pacing & <=0 phaseCorr never add sleep when backend paced >= stepNs
    if (fgOut == FGOutput::XeFG)
        outEligible = (outMult >= 2u);
    else if (fgOut == FGOutput::DLSSG)
        outEligible = state.isRunningOnLinux ? (outMult >= 2u) : (outMult >= 3u);
    else if (fgOut == FGOutput::FSRFG)
        outEligible = (outMult >= 2u);
}

void SyncPresenterBoost(bool enable)
{
    thread_local bool t_presenterBoosted = false;
    if (enable == t_presenterBoosted)
        return;

    FrameLimit::syncPacerThreadPriority(enable);
    t_presenterBoosted = enable;
}

int SleepStaggerUntilNs(uint64_t deadlineNs, uint64_t batchId, bool cappedMode)
{
    FrameLimit::ensureHighResTimerResolution();
    // Never boost presenter thread priority above game render/sim threads under Proton/ntsync
    SyncPresenterBoost(false);

    struct SleepingGuard
    {
        SleepingGuard() { g_presenterSleeping.store(true, std::memory_order_release); }
        ~SleepingGuard() { g_presenterSleeping.store(false, std::memory_order_release); }
    } sleepGuard;

    const std::atomic<bool>* appShuttingDown = &State::Instance().isShuttingDown;
    const uint64_t abortBacklog = cappedMode ? 2ULL : 1ULL;
    auto shouldAbort = [batchId, abortBacklog, appShuttingDown]() -> bool
    {
        if (appShuttingDown->load(std::memory_order_relaxed) || g_shuttingDown.load(std::memory_order_relaxed) ||
            !g_fgSubframeActive.load(std::memory_order_acquire))
        {
            return true;
        }

        const uint64_t gameSeq = g_gameBatchSeq.load(std::memory_order_acquire);
        return gameSeq >= batchId && (gameSeq - batchId) >= abortBacklog;
    };

    static PFN_NtWaitForSingleObject pfnNtWaitForSingleObject = []() -> PFN_NtWaitForSingleObject
    {
        HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
        return hNtdll ? reinterpret_cast<PFN_NtWaitForSingleObject>(GetProcAddress(hNtdll, "NtWaitForSingleObject"))
                      : nullptr;
    }();
    const HANDLE wakeEvent = GetFgWakeEvent();

    int status = 0;
    while (!shouldAbort())
    {
        int64_t nowTicks = 0;
        const uint64_t now = Util::GetTimestampAndQpc(nowTicks);
        if (now >= deadlineNs)
            break;

        const int64_t remaining = static_cast<int64_t>(deadlineNs - now);
        const int64_t overshootReserve = g_staggerOvershootEmaNs.load(std::memory_order_relaxed);
        const int64_t tailNs = ComputeSleepTailNs(overshootReserve);

        if (remaining <= tailNs + kKernelSleepMinSliceNs)
        {
            const int64_t deltaTicks = static_cast<int64_t>(Util::NsToQpc(static_cast<uint64_t>(remaining)));
            const int64_t targetTicks = nowTicks + deltaTicks;
            LARGE_INTEGER qpcNow;
            uint32_t spinIter = 0;
            while (deltaTicks > 0 && QueryPerformanceCounter(&qpcNow) && qpcNow.QuadPart < targetTicks)
            {
                if ((++spinIter & 15u) == 0u && shouldAbort())
                    break;
                FGVV_CPU_PAUSE();
            }
            break;
        }

        const int64_t requestedSleepNs = remaining - tailNs;
        if (wakeEvent != nullptr && pfnNtWaitForSingleObject != nullptr)
        {
            ResetEvent(wakeEvent);
            std::atomic_thread_fence(std::memory_order_seq_cst);
            if (shouldAbort())
                break;

            constexpr NTSTATUS kStatusTimeout = 0x00000102L;
            LARGE_INTEGER dueTime;
            dueTime.QuadPart = -(requestedSleepNs / 100);
            const uint64_t timerStart = Util::GetTimestamp();
            const NTSTATUS waitRes = pfnNtWaitForSingleObject(wakeEvent, FALSE, &dueTime);
            if (waitRes == kStatusTimeout)
            {
                const int64_t actualSleepNs = static_cast<int64_t>(Util::GetTimestamp() - timerStart);
                UpdateStaggerOvershootEma(requestedSleepNs, actualSleepNs);
            }
            else if (waitRes < 0)
            {
                status = 1;
                break;
            }
        }
        else
        {
            const int64_t chunkSleepNs = std::min<int64_t>(requestedSleepNs, 3'500'000);
            const uint64_t timerStart = Util::GetTimestamp();
            status = FrameLimit::sleepDurationNs(chunkSleepNs);
            if (status != 0)
                break;

            if (!shouldAbort())
            {
                const int64_t actualSleepNs = static_cast<int64_t>(Util::GetTimestamp() - timerStart);
                UpdateStaggerOvershootEma(chunkSleepNs, actualSleepNs);
            }
        }
    }

    return status;
}
} // namespace

void FgVirtualVsync::onGamePresentStart()
{
    const uint64_t now = Util::GetTimestamp();
    const DWORD tid = GetCurrentThreadId();
    g_gameThreadId.store(tid, std::memory_order_relaxed);

    bool eligible = false;
    uint32_t mult = 0;
    EvaluateGameEligibility(eligible, mult);
    const float capFps = FrameLimit::targetFps();

    uint64_t nextSeq = 0;
    {
        std::scoped_lock lock(g_gameMutex);
        const uint64_t waitNs = g_pendingGameWaitNs.exchange(0, std::memory_order_relaxed);

        const bool wasCapped = g_game.lastCapFps > 0.0f;
        const bool isCapped = capFps > 0.0f;
        if (wasCapped && !isCapped)
        {
            // Wipe capped window when removing an FPS cap so stale limited frame intervals don't stall uncapped subframes
            g_game.recentHead = 0;
            g_game.recentCount = 0;
        }
        g_game.lastCapFps = capFps;

        if (g_game.lastGamePresentNs > 0 && now > g_game.lastGamePresentNs)
        {
            const uint64_t rawDt = now - g_game.lastGamePresentNs;
            if (rawDt > kStaleBatchGapNs)
            {
                g_game.recentHead = 0;
                g_game.recentCount = 0;
            }
            else if (rawDt >= 1'000'000ULL && rawDt <= 250'000'000ULL)
            {
                uint64_t dt = rawDt;
                // Unconditionally strip presenter/waitable blocking wait so backpressure can never inflate the base interval
                if (g_fgSubframeActive.load(std::memory_order_relaxed) && waitNs > 250'000ULL && dt > waitNs)
                    dt = std::max<uint64_t>(dt - waitNs, 1'000'000ULL);

                g_game.recentBaseNs[g_game.recentHead] = dt;
                g_game.recentHead = (g_game.recentHead + 1) % g_game.recentBaseNs.size();
                g_game.recentCount = std::min(g_game.recentCount + 1, g_game.recentBaseNs.size());
            }
        }
        g_game.lastGamePresentNs = now;

        nextSeq = g_gameBatchSeq.load(std::memory_order_relaxed) + 1ULL;
        auto& slot = g_batchRing[nextSeq & kBatchRingMask];
        slot.batchId = nextSeq;
        slot.submitNs = now;
        slot.baseIntervalNs = ComputeFastBaseIntervalNs(g_game);
        slot.mult = mult;
        slot.actualFrames.store(mult, std::memory_order_relaxed);
        slot.capFps = capFps;
        slot.active = eligible;
        g_gameBatchSeq.store(nextSeq, std::memory_order_release);
        g_gameHasActiveBatch.store(eligible, std::memory_order_relaxed);
    }

    // In uncapped/below-cap mode, wake immediately when the next real frame arrives (backlog >= 1) for 0% FPS loss.
    // In cap-locked mode, allow 1-frame pipelining (wake at backlog >= 2) for flat frame pacing.
    if (g_presenterSleeping.load(std::memory_order_acquire))
    {
        const uint64_t presSeq = g_presenterBatchSeq.load(std::memory_order_acquire);
        const uint64_t wakeBacklog = g_cappedPacingActive.load(std::memory_order_acquire) ? 2ULL : 1ULL;
        if (nextSeq > presSeq && (nextSeq - presSeq) >= wakeBacklog)
        {
            if (HANDLE ev = GetFgWakeEvent())
                SetEvent(ev);
        }
    }
}

void FgVirtualVsync::onGamePresentEnd(uint32_t actualFramesPresented, uint64_t presentBlockNs)
{
    if (presentBlockNs > 0)
        g_pendingGameWaitNs.fetch_add(presentBlockNs, std::memory_order_relaxed);

    if (actualFramesPresented == 0)
        return;

    uint64_t seq = 0;
    {
        std::scoped_lock lock(g_gameMutex);
        seq = g_gameBatchSeq.load(std::memory_order_relaxed);
        if (seq > 0)
        {
            auto& slot = g_batchRing[seq & kBatchRingMask];
            if (slot.batchId == seq)
                slot.actualFrames.store(actualFramesPresented, std::memory_order_release);
        }
    }

    if (actualFramesPresented == 1 && seq > 0 && g_presenterSleeping.load(std::memory_order_acquire) &&
        g_presenterBatchSeq.load(std::memory_order_acquire) == seq)
    {
        if (HANDLE ev = GetFgWakeEvent())
            SetEvent(ev);
    }
}

void FgVirtualVsync::onGameInactive()
{
    if (!g_gameHasActiveBatch.load(std::memory_order_relaxed) && !g_fgSubframeActive.load(std::memory_order_relaxed))
        return;

    {
        std::scoped_lock lock(g_gameMutex);
        if (g_gameHasActiveBatch.load(std::memory_order_relaxed))
        {
            const uint64_t nextSeq = g_gameBatchSeq.load(std::memory_order_relaxed) + 1ULL;
            auto& slot = g_batchRing[nextSeq & kBatchRingMask];
            slot.batchId = nextSeq;
            slot.submitNs = Util::GetTimestamp();
            slot.baseIntervalNs = 0;
            slot.mult = 0;
            slot.actualFrames.store(0, std::memory_order_relaxed);
            slot.capFps = 0.0f;
            slot.active = false;
            g_gameBatchSeq.store(nextSeq, std::memory_order_release);
            g_gameHasActiveBatch.store(false, std::memory_order_relaxed);
        }
        g_game = {};
        g_pendingGameWaitNs.store(0, std::memory_order_relaxed);
    }

    if (g_fgSubframeActive.exchange(false, std::memory_order_release))
    {
        if (HANDLE ev = GetFgWakeEvent())
            SetEvent(ev);
    }
}

void FgVirtualVsync::recordGameWaitNs(uint64_t waitNs)
{
    if (waitNs > 0)
        g_pendingGameWaitNs.fetch_add(waitNs, std::memory_order_relaxed);
}

FgPresentPlan FgVirtualVsync::planOutputPresent(bool fromVulkan, FgPresentMode presentMode)
{
    FgPresentPlan plan {};
    plan.fromVulkan = fromVulkan;

    if (g_shuttingDown.load(std::memory_order_relaxed) || State::Instance().isShuttingDown.load(std::memory_order_relaxed))
        return plan;

    if (fromVulkan)
    {
        g_vulkanOutputOwned.store(true, std::memory_order_release);
    }
    else
    {
        if (g_vulkanOutputOwned.load(std::memory_order_acquire) ||
            (State::Instance().isRunningOnLinux && FrameLimit::hasRecentVulkanPresent()))
        {
            return plan;
        }
    }

    const uint64_t latestSeq = g_gameBatchSeq.load(std::memory_order_acquire);
    if (latestSeq == 0)
    {
        if (g_fgSubframeActive.load(std::memory_order_relaxed))
        {
            std::scoped_lock lock(g_presenterMutex);
            ResetPresenterPacingLocked(true);
        }
        SyncPresenterBoost(false);
        return plan;
    }

    const DWORD curTid = GetCurrentThreadId();
    const DWORD gameTid = g_gameThreadId.load(std::memory_order_relaxed);
    const bool separatePresentThread = (gameTid != 0 && curTid != gameTid);

    bool vblankLocked = false;
    uint64_t refreshPeriodNs = 0;
    FrameLimit::getVBlankState(vblankLocked, refreshPeriodNs);

    bool disableBoost = false;
    do
    {
        std::scoped_lock lock(g_presenterMutex);
        const uint64_t now = Util::GetTimestamp();

        BatchCopy latest {};
        if (!ReadBatchSlot(latestSeq, latest) || !separatePresentThread ||
            (now > latest.submitNs && (now - latest.submitNs) > kStaleBatchGapNs))
        {
            ResetPresenterPacingLocked(true);
            disableBoost = true;
            break;
        }

        // Refresh live actualFrames for active batch (e.g. scene cut reported on GamePresentEnd)
        if (g_pres.currentBatchId > 0)
        {
            if ((latestSeq - g_pres.currentBatchId) >= kBatchRingSize)
            {
                g_pres.currentBatchId = 0;
                g_pres.currentBatchDone = 0;
                g_pres.currentBatchExpected = 0;
                g_pres.nextTargetNs = 0;
                g_pres.phaseCorrNs = 0.0;
            }
            else
            {
                BatchCopy cur {};
                if (ReadBatchSlot(g_pres.currentBatchId, cur))
                    g_pres.currentBatchExpected = std::max<uint32_t>(cur.actualFrames, 1u);
            }
        }

        // Fallback timeout ONLY when a newer batch has arrived and post-present edge stalled past batch deadline
        if (g_pres.currentBatchId > 0 && g_pres.currentBatchDone < g_pres.currentBatchExpected &&
            latestSeq > g_pres.currentBatchId && g_pres.lastOutputEdgeNs > 0 && now > g_pres.lastOutputEdgeNs &&
            g_pres.lastStepNs > 0 && (now - g_pres.lastOutputEdgeNs) > (g_pres.lastStepNs * 7ULL) / 4ULL &&
            g_pres.batchDeadlineEndNs > 0 && now >= g_pres.batchDeadlineEndNs)
        {
            g_pres.currentBatchDone = g_pres.currentBatchExpected;
        }

        if (g_pres.currentBatchId == 0 || g_pres.currentBatchDone >= g_pres.currentBatchExpected)
        {
            uint64_t nextBatchSeq = 0;
            if (g_pres.currentBatchId == 0)
                nextBatchSeq = latestSeq;
            else if (g_pres.currentBatchId < latestSeq)
                nextBatchSeq = g_pres.currentBatchId + 1ULL;
            else
            {
                // Extra output present without a new game batch yet: pass through without sleeping
                plan.active = g_fgSubframeActive.load(std::memory_order_relaxed);
                plan.batchId = g_pres.currentBatchId;
                plan.multiplier = g_pres.activeMult;
                plan.deadlineNs = 0;
                break;
            }

            BatchCopy batch {};
            if (!ReadBatchSlot(nextBatchSeq, batch) || !batch.active || batch.mult < 2u)
            {
                ResetPresenterPacingLocked(true);
                disableBoost = true;
                break;
            }

            const bool sourceChanged = (g_pres.activeMult != 0 && g_pres.lastFromVulkan != fromVulkan);
            const bool wasCapped = g_pres.lastCapFps > 0.0f;
            const bool isCapped = batch.capFps > 0.0f;
            const bool capChanged =
                (wasCapped != isCapped) ||
                (isCapped && std::abs(batch.capFps - g_pres.lastCapFps) > std::max(1.0f, g_pres.lastCapFps * 0.05f));

            if (sourceChanged || capChanged)
            {
                ResetPresenterPacingLocked(true);
            }
            else if (g_pres.activeMult != 0 && g_pres.activeMult != batch.mult)
            {
                // Scale phase correction proportionally when Dynamic MFG changes multiplier smoothly
                g_pres.phaseCorrNs *= static_cast<double>(g_pres.activeMult) / static_cast<double>(batch.mult);
            }

            const double multD = static_cast<double>(batch.mult);
            const double capBaseNs =
                isCapped ? std::clamp((1'000'000'000.0 / static_cast<double>(batch.capFps)) * multD,
                                      100'000.0 * multD, 100'000'000.0 * multD)
                         : 0.0;
            const double measuredBaseNs = static_cast<double>(batch.baseIntervalNs);
            const bool meetingCap = isCapped && (measuredBaseNs <= 0.0 || measuredBaseNs <= capBaseNs * 1.03);

            double idealStepNs = 0.0;
            if (meetingCap)
            {
                // Regime A (capped & keeping up): lock to exact constant cap period for a razor-flat graph
                idealStepNs = std::clamp(capBaseNs / multD, 100'000.0, 100'000'000.0);
                g_pres.phaseCorrNs = std::clamp(g_pres.phaseCorrNs, -0.08 * idealStepNs, 0.0);
            }
            else if (measuredBaseNs > 0.0)
            {
                // Regime B (uncapped or dipping below cap): 6% headroom burst-spreader with zero positive correction
                idealStepNs = std::clamp((measuredBaseNs / multD) * 0.94, 100'000.0, 100'000'000.0);
                g_pres.phaseCorrNs = std::clamp(g_pres.phaseCorrNs, -0.15 * idealStepNs, 0.0);
            }

            if (idealStepNs <= 0.0)
            {
                g_pres.currentBatchId = nextBatchSeq;
                g_pres.currentBatchExpected = std::max<uint32_t>(batch.actualFrames, 1u);
                g_pres.currentBatchDone = 1u;
                g_pres.activeMult = batch.mult;
                g_pres.lastCapFps = batch.capFps;
                g_pres.lastFromVulkan = fromVulkan;
                g_pres.currentBatchCapped = false;
                g_cappedPacingActive.store(false, std::memory_order_release);
                g_presenterBatchSeq.store(nextBatchSeq, std::memory_order_release);
                g_fgSubframeActive.store(false, std::memory_order_release);
                disableBoost = true;
                break;
            }

            // Bypass CPU pacing ONLY when strict FIFO is genuinely VBlank-locked at 1:1 refresh;
            // FIFO_RELAXED / FIFO_LATEST_READY and VRR-below-refresh always need Virtual VSync!
            const bool bypassForFixedVsync =
                (presentMode == FgPresentMode::FifoStrict) && vblankLocked && refreshPeriodNs > 0 &&
                idealStepNs <= static_cast<double>(refreshPeriodNs) * 1.02;

            if (bypassForFixedVsync)
            {
                g_pres.currentBatchId = nextBatchSeq;
                g_pres.currentBatchExpected = std::max<uint32_t>(batch.actualFrames, 1u);
                g_pres.currentBatchDone = 1u;
                g_pres.activeMult = batch.mult;
                g_pres.lastCapFps = batch.capFps;
                g_pres.lastFromVulkan = fromVulkan;
                g_pres.currentBatchCapped = false;
                g_pres.nextTargetNs = 0;
                g_pres.batchDeadlineEndNs = 0;
                g_cappedPacingActive.store(false, std::memory_order_release);
                g_presenterBatchSeq.store(nextBatchSeq, std::memory_order_release);
                g_liveMultiplier.store(0, std::memory_order_relaxed);
                g_hwScheduledActive.store(false, std::memory_order_release);
                g_fgSubframeActive.store(false, std::memory_order_release);
                disableBoost = true;
                plan.bypassForFixedVsync = true;
                plan.multiplier = batch.mult;
                break;
            }

            g_pres.currentBatchId = nextBatchSeq;
            g_pres.currentBatchExpected = std::max<uint32_t>(batch.actualFrames, 1u);
            g_pres.currentBatchDone = 1u;
            g_pres.activeMult = batch.mult;
            g_pres.lastCapFps = batch.capFps;
            g_pres.lastFromVulkan = fromVulkan;
            g_pres.idealStepNs = idealStepNs;
            g_pres.currentBatchCapped = meetingCap;
            g_pres.curBatchUsedHwSchedule = false;
            g_cappedPacingActive.store(meetingCap, std::memory_order_release);

            const uint64_t stepNs = std::clamp<uint64_t>(
                static_cast<uint64_t>(std::llround(idealStepNs + g_pres.phaseCorrNs)), 100'000ULL, 100'000'000ULL);
            g_pres.currentStepNs = stepNs;
            g_pres.lastStepNs = stepNs;

            const uint64_t backlog = (latestSeq > nextBatchSeq) ? (latestSeq - nextBatchSeq) : 0ULL;
            const uint64_t abortBacklog = meetingCap ? 2ULL : 1ULL;
            const bool isFinal = (g_pres.currentBatchExpected <= 1u);

            // Uncapped subframe 0 always presents immediately (0% FPS loss).
            // In cap-locked mode, gently phase-lock early subframe 0 arrivals to lastBatchFinalEdgeNs + stepNs
            // (capped to stepNs/2 so late frames are never delayed) to eliminate the inter-batch sawtooth.
            uint64_t deadlineNs = 0ULL;
            if (meetingCap && !isFinal && backlog < abortBacklog && g_pres.lastBatchFinalEdgeNs > 0)
            {
                const uint64_t idealStart = g_pres.lastBatchFinalEdgeNs + stepNs;
                if (idealStart > now)
                    deadlineNs = now + std::min<uint64_t>(idealStart - now, stepNs / 2ULL);
            }

            const uint64_t effectiveEdge = (deadlineNs > now) ? deadlineNs : now;
            if (!isFinal && backlog < abortBacklog)
            {
                g_pres.nextTargetNs = effectiveEdge + stepNs;
                g_pres.batchDeadlineEndNs = effectiveEdge + stepNs * g_pres.currentBatchExpected;
            }
            else
            {
                g_pres.nextTargetNs = 0;
                g_pres.batchDeadlineEndNs = 0;
            }

            g_presenterBatchSeq.store(nextBatchSeq, std::memory_order_release);
            g_liveMultiplier.store(batch.mult, std::memory_order_relaxed);
            g_fgSubframeActive.store(true, std::memory_order_release);

            plan.active = true;
            plan.batchId = nextBatchSeq;
            plan.multiplier = batch.mult;
            plan.deadlineNs = (backlog >= abortBacklog || isFinal) ? 0ULL : deadlineNs;
            plan.stepNs = stepNs;
            plan.isBatchStart = true;
            plan.isSubframeFinal = isFinal;
            plan.backlogFlush = (backlog >= abortBacklog);
            plan.cappedMode = meetingCap;
            // Avoid compositor present-timing refresh quantization on Linux/Wayland/RADV or when uncapped
            plan.forceCpuWait = !meetingCap || State::Instance().isRunningOnLinux;
            break;
        }

        // Subframe 1..actualFrames-1 of the current batch
        const bool bypassForFixedVsync =
            (presentMode == FgPresentMode::FifoStrict) && vblankLocked && refreshPeriodNs > 0 &&
            g_pres.idealStepNs > 0.0 && g_pres.idealStepNs <= static_cast<double>(refreshPeriodNs) * 1.02;
        if (bypassForFixedVsync)
        {
            ++g_pres.currentBatchDone;
            g_liveMultiplier.store(0, std::memory_order_relaxed);
            g_hwScheduledActive.store(false, std::memory_order_release);
            g_fgSubframeActive.store(false, std::memory_order_release);
            disableBoost = true;
            plan.bypassForFixedVsync = true;
            plan.multiplier = g_pres.activeMult;
            break;
        }

        ++g_pres.currentBatchDone;
        const bool isFinal = (g_pres.currentBatchDone >= g_pres.currentBatchExpected);
        const uint64_t stepNs = g_pres.currentStepNs > 0 ? g_pres.currentStepNs : 1'000'000ULL;
        const uint64_t backlog = (latestSeq > g_pres.currentBatchId) ? (latestSeq - g_pres.currentBatchId) : 0ULL;
        const uint64_t abortBacklog = g_pres.currentBatchCapped ? 2ULL : 1ULL;

        uint64_t deadlineNs = 0;
        if (backlog >= abortBacklog)
        {
            deadlineNs = 0;
            g_pres.nextTargetNs = 0;
            plan.backlogFlush = true;
        }
        else
        {
            const uint64_t maxLookahead = stepNs * static_cast<uint64_t>(std::max(g_pres.activeMult, 2u) + 1u);
            if (g_pres.nextTargetNs > now)
            {
                deadlineNs = ((g_pres.nextTargetNs - now) <= maxLookahead) ? g_pres.nextTargetNs : (now + stepNs);
            }

            if (!isFinal)
            {
                const uint64_t effectiveEdge = (deadlineNs > now) ? deadlineNs : now;
                g_pres.nextTargetNs = effectiveEdge + stepNs;
            }
            else
            {
                g_pres.nextTargetNs = 0;
            }
        }

        g_fgSubframeActive.store(true, std::memory_order_release);

        plan.active = true;
        plan.batchId = g_pres.currentBatchId;
        plan.multiplier = g_pres.activeMult;
        plan.deadlineNs = deadlineNs;
        plan.stepNs = stepNs;
        plan.isBatchStart = false;
        plan.isSubframeFinal = isFinal;
        plan.cappedMode = g_pres.currentBatchCapped;
        plan.forceCpuWait = !g_pres.currentBatchCapped || State::Instance().isRunningOnLinux;
    } while (false);

    if (disableBoost)
        SyncPresenterBoost(false);
    return plan;
}

void FgVirtualVsync::sleepForPlan(const FgPresentPlan& plan)
{
    if (!plan.active || plan.deadlineNs == 0 || plan.hwScheduled)
        return;

    if (const int res = SleepStaggerUntilNs(plan.deadlineNs, plan.batchId, plan.cappedMode); res != 0)
    {
        static bool errorLogged = false;
        if (!errorLogged)
        {
            LOG_ERROR("FG virtual vsync sleep failed: {}", res);
            errorLogged = true;
        }
    }
}

void FgVirtualVsync::onOutputPresentEnd(const FgPresentPlan& plan, bool succeeded)
{
    if (!plan.active)
        return;

    const uint64_t postPresentNs = Util::GetTimestamp();
    const uint64_t edgeTs = (plan.hwScheduled && plan.deadlineNs > postPresentNs) ? plan.deadlineNs : postPresentNs;

    {
        std::scoped_lock lock(g_presenterMutex);
        g_pres.lastOutputEdgeNs = postPresentNs;

        if (plan.hwScheduled)
        {
            g_pres.curBatchUsedHwSchedule = true;
            if (plan.deadlineNs > g_pres.lastScheduledTargetNs)
                g_pres.lastScheduledTargetNs = plan.deadlineNs;
        }

        if (plan.isBatchStart && g_pres.lastBatchFinalEdgeNs > 0 && plan.stepNs > 0 &&
            edgeTs > g_pres.lastBatchFinalEdgeNs && g_pres.idealStepNs > 0.0)
        {
            const uint64_t tailGapNs = edgeTs - g_pres.lastBatchFinalEdgeNs;
            const double multD = static_cast<double>(std::max(plan.multiplier, 2u));
            const double baseEstNs = static_cast<double>(plan.stepNs) * multD;

            if (plan.backlogFlush)
            {
                g_pres.phaseCorrNs -= 0.04 * g_pres.idealStepNs;
            }
            else if (g_pres.currentBatchCapped)
            {
                // Decay back to 0 in cap-locked mode so stepNs stays pinned to the exact cap period
                g_pres.phaseCorrNs *= 0.85;
            }
            else if (tailGapNs < static_cast<uint64_t>(baseEstNs * 1.5))
            {
                const double gapErrNs = static_cast<double>(tailGapNs) - static_cast<double>(plan.stepNs);
                const double gain = (gapErrNs < 0.0) ? 0.25 : 0.15;
                g_pres.phaseCorrNs += gain * (gapErrNs / multD);
            }

            // Strictly <= 0 so Virtual VSync can tighten step slightly when behind, never stretch slower than target
            const double minCorr = g_pres.currentBatchCapped ? (-0.08 * g_pres.idealStepNs) : (-0.15 * g_pres.idealStepNs);
            g_pres.phaseCorrNs = std::clamp(g_pres.phaseCorrNs, minCorr, 0.0);
        }

        if (plan.isSubframeFinal)
        {
            g_pres.lastBatchFinalEdgeNs = edgeTs;
            g_pres.lastBatchHadHwScheduled = g_pres.curBatchUsedHwSchedule;
            g_hwScheduledActive.store(g_pres.curBatchUsedHwSchedule, std::memory_order_release);
            g_pres.curBatchUsedHwSchedule = false;
            if (!g_pres.lastBatchHadHwScheduled)
                g_pres.lastScheduledTargetNs = 0;
        }
    }

    if (succeeded && !plan.hwScheduled)
    {
        std::scoped_lock tlock(g_telemetryMutex);
        PushFrameTimeMs(g_telemetry.postFrameTimesMs, g_telemetry.postHead, g_telemetry.postCount,
                        g_telemetry.lastPostEdgeNs, postPresentNs);
        g_telemetry.lastPostEdgeNs = postPresentNs;
    }
}

void FgVirtualVsync::recordScanoutSample(uint64_t scanoutQpcNs)
{
    if (scanoutQpcNs == 0 || !g_fgSubframeActive.load(std::memory_order_relaxed))
        return;

    const uint64_t nowWall = Util::GetTimestamp();
    std::scoped_lock tlock(g_telemetryMutex);
    if (g_telemetry.lastScanoutQpcNs > 0 && scanoutQpcNs > g_telemetry.lastScanoutQpcNs)
    {
        PushFrameTimeMs(g_telemetry.scanoutFrameTimesMs, g_telemetry.scanoutHead, g_telemetry.scanoutCount,
                        g_telemetry.lastScanoutQpcNs, scanoutQpcNs);
    }
    if (scanoutQpcNs > g_telemetry.lastScanoutQpcNs)
        g_telemetry.lastScanoutQpcNs = scanoutQpcNs;
    g_telemetry.lastScanoutSampleWallNs = nowWall;
}

void FgVirtualVsync::setVulkanOutputOwned(bool owned)
{
    g_vulkanOutputOwned.store(owned, std::memory_order_release);
}

bool FgVirtualVsync::isActive() { return g_fgSubframeActive.load(std::memory_order_relaxed); }

bool FgVirtualVsync::isVulkanOutputOwned() { return g_vulkanOutputOwned.load(std::memory_order_relaxed); }

FgVirtualVsyncStats FgVirtualVsync::getStats()
{
    FgVirtualVsyncStats stats {};
    stats.active = g_fgSubframeActive.load(std::memory_order_relaxed);
    stats.hwScheduled = g_hwScheduledActive.load(std::memory_order_relaxed);
    stats.multiplier = g_liveMultiplier.load(std::memory_order_relaxed);

    if (!stats.active)
        return stats;

    const uint64_t nowWall = Util::GetTimestamp();
    std::scoped_lock tlock(g_telemetryMutex);
    const bool scanoutFresh =
        g_telemetry.scanoutCount >= 8 && g_telemetry.lastScanoutSampleWallNs > 0 &&
        nowWall >= g_telemetry.lastScanoutSampleWallNs &&
        (nowWall - g_telemetry.lastScanoutSampleWallNs) <= kScanoutFreshWindowNs;

    if (scanoutFresh)
    {
        stats.scanoutMeasured = true;
        stats.jitterUs = FrameLimit::computeHonestJitterUs(g_telemetry.scanoutFrameTimesMs.data(),
                                                           g_telemetry.scanoutFrameTimesMs.size(),
                                                           g_telemetry.scanoutHead, g_telemetry.scanoutCount,
                                                           &stats.worstSpikeUs);
    }
    else if (g_telemetry.postCount >= 8)
    {
        stats.scanoutMeasured = false;
        stats.jitterUs = FrameLimit::computeHonestJitterUs(g_telemetry.postFrameTimesMs.data(),
                                                           g_telemetry.postFrameTimesMs.size(), g_telemetry.postHead,
                                                           g_telemetry.postCount, &stats.worstSpikeUs);
    }

    return stats;
}

bool FgVirtualVsync::getRecentFrameTimes(float* outMs, int maxCount, int& outCount, float& outMinMs, float& outMaxMs)
{
    if (outMs == nullptr || maxCount <= 0 || !isActive())
        return false;

    const uint64_t nowWall = Util::GetTimestamp();
    std::scoped_lock tlock(g_telemetryMutex);
    const bool scanoutFresh =
        g_telemetry.scanoutCount > 2 && g_telemetry.lastScanoutSampleWallNs > 0 &&
        nowWall >= g_telemetry.lastScanoutSampleWallNs &&
        (nowWall - g_telemetry.lastScanoutSampleWallNs) <= kScanoutFreshWindowNs;

    if (scanoutFresh)
    {
        CopyRingFrameTimes(g_telemetry.scanoutFrameTimesMs, g_telemetry.scanoutHead, g_telemetry.scanoutCount, outMs,
                           maxCount, outCount, outMinMs, outMaxMs);
        return outCount > 2;
    }

    if (g_telemetry.postCount > 2)
    {
        CopyRingFrameTimes(g_telemetry.postFrameTimesMs, g_telemetry.postHead, g_telemetry.postCount, outMs, maxCount,
                           outCount, outMinMs, outMaxMs);
        return outCount > 2;
    }

    return false;
}

void FgVirtualVsync::Shutdown()
{
    g_shuttingDown.store(true, std::memory_order_release);
    g_fgSubframeActive.store(false, std::memory_order_release);
    if (HANDLE ev = GetFgWakeEvent())
        SetEvent(ev);
}
