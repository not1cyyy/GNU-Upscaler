#pragma once
#include "SysUtils.h"

class FrameLimit
{
  public:
    enum class Mode : int
    {
        FrontEdgeJit = 0,
        FrontEdgeSync = 1,
        BackEdge = 2,
    };

    struct SyncStats
    {
        double detectedRefreshHz = 0.0;
        bool vblankLocked = false;
        bool displayTimingActive = false;
        bool presentTimingExtActive = false;
        bool displayTimingScheduleActive = false;
        bool presentWaitActive = false;
        bool simStartActive = false;
        bool earlyAcquireActive = false;
        bool gamescopeLimiterDetected = false;
        bool fgSubframePacingActive = false;
        bool fgSubframeHwScheduled = false;
        bool fgSubframeScanoutMeasured = false;
        bool gpuSyncActive = false;
        bool gpuSyncStrict = false;
        bool calibratedTimestampsActive = false;
        bool externalLimiterDetected = false;
        bool priorityBoostActive = false;
        int activeMaxInFlight = 0;
        uint32_t fgSubframeMultiplier = 0;
        uint64_t lastCpuWorkUs = 0;
        uint64_t lastGpuWorkUs = 0;
        uint64_t lastGpuJitterUs = 0;
        uint64_t lastPacingJitterUs = 0;
        uint64_t lastPacingWorstSpikeUs = 0;
        uint64_t lastPresentMarginUs = 0;
        uint64_t lastTimerOvershootUs = 0;
    };

    static void shutdown();
    static void ensureHighResTimerResolution();
    static void syncPacerThreadPriority(bool enable);
    static void getVBlankState(bool& outLocked, uint64_t& outRefreshPeriodNs);
    static uint64_t convertQpcToDisplayTimeNs(uint64_t targetQpcNs, uint64_t maxAheadNs);
    static uint64_t computeHonestJitterUs(const float* ring, size_t cap, size_t head, size_t count,
                                          uint64_t* outWorstSpikeUs = nullptr);

    static int sleepDurationNs(int64_t ns);
    static int sleepUntilNs(uint64_t deadlineNs);

    static void registerWaitableHandle(HANDLE handle);
    static bool isTrackedWaitable(HANDLE handle);
    static bool isFrontEdgeJitActive();

    static void onSimulationStart();
    static void onVulkanAcquire(uint64_t acquireDurationNs, bool dxgiBacked = false);
    static void recordPresentDuration(uint64_t presentDurationNs);

    static void onFgGamePresentStart();
    static void onFgGamePresentEnd(uint32_t actualFramesPresented = 0, uint64_t presentBlockNs = 0);
    static void recordFgGameWaitNs(uint64_t waitNs);
    static bool isSubframePacingActive();

    static void markCpuWorkEnd();
    static int activeGpuSyncDepth(bool fgActive);
    static void recordGpuCompletion(uint64_t submitNs, uint64_t completeNs, int syncDepth, bool wasBusy);

    static void prePresent(bool fgActive);
    static void postPresent(bool fgActive);
    static void sleep(bool fgActive);

    // The presented frame rate to limit to, 0 = none: the FPS limit, or XeFG's Dynamic MFG target while it runs with
    // "Use target as cap" when that is lower. Every limiter path (Reflex, XeLL, the low latency outputs, this one)
    // uses it.
    static float targetFps();
    static bool isLimitingActive();
    static bool isGpuSyncActive();
    static Mode currentMode();
    static int maxInFlightPresents();

    static void markVulkanPresent();
    static bool hasRecentVulkanPresent();
    static void markDxgiPresent();
    static bool hasRecentDxgiPresent();

    static void recordScanoutTimestamp(uint64_t submitNs, uint64_t scanoutNs, uint64_t reportedRefreshNs,
                                       uint64_t presentMarginNs, bool isVsyncMode, bool fromDisplayTiming,
                                       bool fromPresentTimingExt = false);
    static void calibrateDisplayClock(uint64_t displayActualNs, uint64_t scanoutQpcNs, bool immediate = false);
    static uint64_t getDesiredDisplayTimeNs(bool useActiveDxgiFrame = false, bool targetQpcDomain = false);
    static uint64_t alignDeadlineToVBlank(uint64_t deadlineNs, uint64_t intervalNs);
    static void getRecentFrameTimes(float* outMs, int maxCount, int& outCount, float& outMinMs, float& outMaxMs);
    static SyncStats getStats();
};
