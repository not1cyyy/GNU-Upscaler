#include "pch.h"
#include "InputCollection.h"
#include <Util.h>

#include <thread>
#include <algorithm>
#include <cmath>
#include <intrin.h>

void InputCollection::writeLiveSinks()
{
    const uint64_t packed = (uint64_t) cumulativeX | ((uint64_t) cumulativeY << 32);

    // Single aligned 64-bit store, so the GPU never sees x and y from different events
    for (auto sink : liveSinks)
        *sink = packed;

    // Flush the write-combining buffers so the value reaches memory right away
    _mm_sfence();
}

int InputCollection::findSlotLocked(uint64_t frameId) const
{
    const auto direct = frameId % 8;
    if (slotFrameIds[direct] == frameId)
        return static_cast<int>(direct);

    for (int i = 0; i < 8; ++i)
    {
        if (slotFrameIds[i] == frameId)
            return i;
    }

    if (lastSimFrameId != UINT64_MAX)
    {
        const auto lastIdx = lastSimFrameId % 8;
        if (slotFrameIds[lastIdx] == lastSimFrameId)
            return static_cast<int>(lastIdx);
    }

    return static_cast<int>(direct);
}

int InputCollection::findSimToSimSlotLocked(uint64_t frameId) const
{
    const auto direct = frameId % 8;
    if (simToSimFrameIds[direct] == frameId)
        return static_cast<int>(direct);

    for (int i = 0; i < 8; ++i)
    {
        if (simToSimFrameIds[i] == frameId)
            return i;
    }

    if (lastSimFrameId != UINT64_MAX)
    {
        const auto lastIdx = lastSimFrameId % 8;
        if (simToSimFrameIds[lastIdx] == lastSimFrameId)
            return static_cast<int>(lastIdx);
    }

    return static_cast<int>(direct);
}

void InputCollection::addNewDelta(InputDelta delta)
{
    const uint64_t nowNs = Util::GetTimestamp();
    const uint64_t prevNs = lastMouseEventNs.exchange(nowNs, std::memory_order_relaxed);
    if (prevNs > 0 && nowNs > prevNs)
    {
        const double dtMs = static_cast<double>(nowNs - prevNs) / 1'000'000.0;
        if (dtMs >= 0.05 && dtMs <= 50.0)
        {
            const double clamped = std::clamp(dtMs, 0.125, 16.0);
            const double prevAvg = avgMousePollMs.load(std::memory_order_relaxed);
            avgMousePollMs.store(prevAvg * 0.9 + clamped * 0.1, std::memory_order_relaxed);
        }
    }

    {
        std::unique_lock<std::shared_mutex> lock(mutex);

        for (auto& inputDelta : simToPresentDeltas)
        {
            inputDelta += delta;
        }

        cumulativeX += (uint32_t) delta.x;
        cumulativeY += (uint32_t) delta.y;
        const uint64_t packed = (uint64_t) cumulativeX | ((uint64_t) cumulativeY << 32);
        atomicCumulativePacked.store(packed, std::memory_order_release);
        writeLiveSinks();

        const int64_t travel =
            std::abs(static_cast<int64_t>(delta.x)) + std::abs(static_cast<int64_t>(delta.y));
        if (travel > 0)
            State::Instance().mouseMotionCounter.fetch_add(travel, std::memory_order_relaxed);
    }

    std::unique_lock<std::shared_mutex> lock(simDeltasMutex);
    inProgressSimToSimDelta += delta;
}

InputDelta InputCollection::readSimsDelta(uint64_t frameId)
{
    std::shared_lock<std::shared_mutex> lock(simDeltasMutex);
    return simToSimDeltas[findSimToSimSlotLocked(frameId)];
}

void InputCollection::startCollectingForFrame(uint64_t frameId)
{
    const uint64_t nowNs = Util::GetTimestamp();
    {
        std::unique_lock<std::shared_mutex> lock(mutex);

        if (frameId == lastSimFrameId)
            return;

        lastSimFrameId = frameId;
        lastSimStartNs.store(nowNs, std::memory_order_relaxed);

        auto index = frameId % 8;
        slotFrameIds[index] = frameId;
        simToPresentDeltas[index] = { 0, 0, nowNs };
        simStartCumulative[index] = { (int32_t) cumulativeX, (int32_t) cumulativeY };
    }

    std::unique_lock<std::shared_mutex> lock(simDeltasMutex);

    auto index = frameId % 8;
    simToSimFrameIds[index] = frameId;
    simToSimDeltas[index] = inProgressSimToSimDelta;
    inProgressSimToSimDelta = { 0, 0 };
}

InputDelta InputCollection::readDeltaSinceSim(uint64_t frameId)
{
    std::shared_lock<std::shared_mutex> lock(mutex);
    return simToPresentDeltas[findSlotLocked(frameId)];
}

DirectX::XMINT2 InputCollection::readCumulativeAtSim(uint64_t frameId)
{
    std::shared_lock<std::shared_mutex> lock(mutex);
    return simStartCumulative[findSlotLocked(frameId)];
}

DirectX::XMINT2 InputCollection::readLiveCumulative() const
{
    const uint64_t packed = atomicCumulativePacked.load(std::memory_order_acquire);
    return { static_cast<int32_t>(static_cast<uint32_t>(packed)),
             static_cast<int32_t>(static_cast<uint32_t>(packed >> 32)) };
}

void InputCollection::registerLiveSink(void* sink)
{
    if (sink == nullptr)
        return;

    std::unique_lock<std::shared_mutex> lock(mutex);

    liveSinks.push_back((volatile uint64_t*) sink);
    writeLiveSinks();
}

void InputCollection::unregisterLiveSink(void* sink)
{
    std::unique_lock<std::shared_mutex> lock(mutex);
    std::erase(liveSinks, (volatile uint64_t*) sink);
}
