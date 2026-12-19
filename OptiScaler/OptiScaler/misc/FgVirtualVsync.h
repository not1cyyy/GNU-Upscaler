#pragma once
#include "SysUtils.h"
#include <cstdint>

enum class FgPresentMode : uint8_t
{
    ImmediateOrMailbox = 0,       // IMMEDIATE, MAILBOX, DXGI SyncInterval == 0
    FifoStrict = 1,               // VK_PRESENT_MODE_FIFO_KHR, DXGI SyncInterval > 0
    FifoRelaxedOrLatestReady = 2, // FIFO_RELAXED or FIFO_LATEST_READY (always needs pacing)
};

struct FgVirtualVsyncStats
{
    bool active = false;
    bool hwScheduled = false;
    bool scanoutMeasured = false;
    uint32_t multiplier = 0;
    uint64_t jitterUs = 0;
    uint64_t worstSpikeUs = 0;
};

struct FgPresentPlan
{
    uint64_t deadlineNs = 0;    // Target QPC ns for this subframe (0 = present immediately)
    uint64_t batchId = 0;
    uint64_t stepNs = 0;
    uint32_t multiplier = 0;
    bool active = false;
    bool fromVulkan = false;
    bool hwScheduled = false;   // Set to true by VulkanFrameSync if compositor/HW scheduled it
    bool bypassForFixedVsync = false;
    bool isBatchStart = false;
    bool isSubframeFinal = false;
    bool backlogFlush = false;
    bool forceCpuWait = false;
    bool cappedMode = false;
};

class FgVirtualVsync
{
  public:
    static void onGamePresentStart();
    static void onGamePresentEnd(uint32_t actualFramesPresented = 0, uint64_t presentBlockNs = 0);
    static void onGameInactive();
    static void recordGameWaitNs(uint64_t waitNs);

    static FgPresentPlan planOutputPresent(bool fromVulkan, FgPresentMode presentMode);
    static void sleepForPlan(const FgPresentPlan& plan);
    static void onOutputPresentEnd(const FgPresentPlan& plan, bool succeeded);

    static void recordScanoutSample(uint64_t scanoutQpcNs);
    static void setVulkanOutputOwned(bool owned);

    static bool isActive();
    static bool isVulkanOutputOwned();
    static FgVirtualVsyncStats getStats();
    static bool getRecentFrameTimes(float* outMs, int maxCount, int& outCount, float& outMinMs, float& outMaxMs);
    static void Shutdown();
};
