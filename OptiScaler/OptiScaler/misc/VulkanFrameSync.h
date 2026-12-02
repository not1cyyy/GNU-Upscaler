#pragma once
#include "SysUtils.h"

#include <vulkan/vulkan.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

class VulkanFrameSync
{
  public:
    struct DeviceCaps
    {
        VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
        PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR getSurfaceCaps2 = nullptr;
        bool hasPresentId = false;
        bool hasPresentWait = false;
        bool hasDisplayTiming = false;
        bool hasPresentTiming = false;
        bool hasPresentAtAbsoluteTime = false;
        bool hasCalibratedTimestamps = false;
        bool hasCalibratedQpc = false;
    };

    struct PreparedDeviceCreate
    {
        std::vector<const char*> extensions;
        VkPhysicalDevicePresentIdFeaturesKHR presentIdFeatures {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR
        };
        VkPhysicalDevicePresentWaitFeaturesKHR presentWaitFeatures {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR
        };
        VkPhysicalDevicePresentTimingFeaturesEXT presentTimingFeatures {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_TIMING_FEATURES_EXT
        };
        DeviceCaps caps {};
    };

    struct SwapchainSyncState
    {
        VkDevice device = VK_NULL_HANDLE;
        VkSwapchainKHR swapchain = VK_NULL_HANDLE;
        VkPresentModeKHR creationPresentMode = VK_PRESENT_MODE_FIFO_KHR;
        VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;

        PFN_vkWaitForPresentKHR waitForPresent = nullptr;
        PFN_vkGetRefreshCycleDurationGOOGLE getRefreshCycleDuration = nullptr;
        PFN_vkGetPastPresentationTimingGOOGLE getPastPresentationTiming = nullptr;
        PFN_vkSetSwapchainPresentTimingQueueSizeEXT setPresentTimingQueueSize = nullptr;
        PFN_vkGetSwapchainTimingPropertiesEXT getSwapchainTimingProperties = nullptr;
        PFN_vkGetSwapchainTimeDomainPropertiesEXT getSwapchainTimeDomainProperties = nullptr;
        PFN_vkGetPastPresentationTimingEXT getPastPresentationTimingExt = nullptr;
        PFN_vkGetCalibratedTimestampsKHR getCalibratedTimestamps = nullptr;
        PFN_vkCreateFence createFence = nullptr;
        PFN_vkDestroyFence destroyFence = nullptr;
        PFN_vkWaitForFences waitForFences = nullptr;
        PFN_vkGetFenceStatus getFenceStatus = nullptr;
        PFN_vkResetFences resetFences = nullptr;
        PFN_vkQueueSubmit queueSubmit = nullptr;

        bool hasPresentId = false;
        bool hasPresentWait = false;
        bool hasDisplayTiming = false;
        bool presentTimingExtEnabled = false;
        bool hasPresentAtAbsoluteTime = false;
        bool hasCalibratedTimestamps = false;
        bool hasCalibratedQpc = false;
        bool presentTimingDomainValid = false;
        VkTimeDomainKHR presentTimingDomain = VK_TIME_DOMAIN_CLOCK_MONOTONIC_KHR;
        uint64_t presentTimingDomainId = 0;
        VkPresentStageFlagsEXT presentTimingStageMask = 0;
        uint64_t presentTimingPropsCounter = 0;

        uint64_t nextPresentId = 0;
        uint64_t lastWaitedId = 0;
        uint64_t refreshDurationNs = 0;
        uint32_t nextTimingId = 0;
        uint32_t calibratedSampleCounter = 0;

        struct GpuFenceSlot
        {
            VkFence fence = VK_NULL_HANDLE;
            bool pending = false;
            uint64_t submitNs = 0;
        };
        std::mutex gpuFenceMutex;
        std::array<GpuFenceSlot, 4> gpuFences {};
        size_t gpuFenceHead = 0;

        std::atomic<bool> destroying { false };
        std::atomic<int> inWait { 0 };
        std::mutex waitMutex;
        std::condition_variable waitDoneCv;

        struct TimingLink
        {
            uint64_t presentId = 0;
            uint32_t timingId = 0;
            uint64_t scanoutQpcNs = 0;
        };
        std::mutex timingRingMutex;
        std::array<TimingLink, 16> timingRing {};
        size_t timingRingHead = 0;
    };

    struct PresentScope
    {
        std::shared_ptr<SwapchainSyncState> swapchainState;
        VkPresentIdKHR presentIdInfo {};
        uint64_t assignedPresentId = 0;
        uint64_t usedPresentId = 0;
        uint32_t usedTimingId = 0;
        VkPresentTimesInfoGOOGLE presentTimesInfo {};
        VkPresentTimeGOOGLE presentTime {};
        VkPresentTimingsInfoEXT presentTimingsInfo {};
        VkPresentTimingInfoEXT presentTimingInfo {};
    };

    static void PrepareDeviceExtensions(VkPhysicalDevice physicalDevice, VkInstance physicalDeviceInstance,
                                        PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                        PFN_vkGetPhysicalDeviceFeatures2 getPhysicalDeviceFeatures2,
                                        VkDeviceCreateInfo* createInfo, PreparedDeviceCreate& outPrepared);

    static void OnDeviceCreated(VkDevice device, const DeviceCaps& caps, PFN_vkGetDeviceProcAddr getDeviceProc,
                                PFN_vkWaitForPresentKHR originalWaitForPresent);
    static void OnDeviceDestroyed(VkDevice device);

    static void PrepareSwapchainCreate(VkDevice device, VkSwapchainCreateInfoKHR& localCreateInfo,
                                       const VkSwapchainCreateInfoKHR*& pCreateInfo, bool& outAddedPresentTimingBit,
                                       uint32_t& outSupportedStageMask, bool& outSupportsAbsoluteTime);
    static void OnSwapchainCreated(VkDevice device, VkSwapchainKHR swapchain, VkPresentModeKHR presentMode,
                                   VkSwapchainKHR oldSwapchain, bool presentTimingEnabled = false,
                                   uint32_t supportedPresentStages = 0, bool supportsAbsoluteTime = false);
    static void OnSwapchainDestroyed(VkDevice device, VkSwapchainKHR swapchain);

    static VkPresentModeKHR GetEffectivePresentMode(const VkPresentInfoKHR* pPresentInfo,
                                                    VkPresentModeKHR fallback = VK_PRESENT_MODE_IMMEDIATE_KHR);

    static void SyncGpu(VkQueue queue, const VkPresentInfoKHR* pPresentInfo, int syncDepth);
    static void PreparePresent(VkPresentInfoKHR* pPresentInfo, bool fgPresent, bool dxgiBacked, PresentScope& scope);
    static void PrepareFgPresent(VkPresentInfoKHR* pPresentInfo, uint64_t targetPresentQpcNs, bool& outHwScheduled,
                                 PresentScope& scope);
    static void PostPresent(const PresentScope& scope, VkResult presentResult, uint64_t submitNs,
                            bool fgPresent = false);

    static void Shutdown(bool canJoinThreads);
};
