#pragma once
#include "FFXFeature.h"
#include <upscalers/IFeature_Vk.h>

#include "vk/ffx_api_vk.h"
#include "nvsdk_ngx_vk.h"
#include <proxies/FfxApi_Proxy.h>
#include <shaders/auto_exposure/AE_Vk.h>
#include <shaders/velocity_convert/VC_Vk.h>
#include <shaders/color_clamp/CC_Vk.h>

class FFXFeatureVk : public FFXFeature, public IFeature_Vk
{
  private:
    // FFX SDK dll, the driver provided upscaler or the custom upscaler's dll
    FfxModule* _ffx = nullptr;

    // Custom upscaler dll, nullptr for the regular FFX ones
    CustomFfxModule* _customUpscaler = nullptr;

    std::unique_ptr<AE_Vk> _autoExposure = nullptr;
    bool _customAutoExposure = false;
    std::unique_ptr<VelocityConvert_Vk> _velocityConvert = nullptr;

    std::unique_ptr<ColorClamp_Vk> _colorClamp = nullptr;
    NVSDK_NGX_Resource_VK _clampedColor {};
    HMODULE _cachedFp8Module = nullptr;
    bool _isFp8Model = false;

    NVSDK_NGX_Resource_VK* ClampColorInput(VkCommandBuffer InCmdBuffer, NVSDK_NGX_Resource_VK* InColor,
                                           uint32_t width = 0, uint32_t height = 0);

    uint32_t _pipelineLayouts = 0;
    uint32_t _modelPipelineLayouts = 0;
    bool ReplaceContext(const NVSDK_NGX_Parameter* InParameters);

    // Last logged inputs of the driver provided FSR 4
    struct Fsr4ResourceKey
    {
        uint32_t width = 0;
        uint32_t height = 0;
        int vkFormat = 0;
        uint32_t ffxFormat = 0;
        uint32_t usage = 0;
        bool present = false;
        bool hasVkRes = false;
        bool operator==(const Fsr4ResourceKey&) const = default;
    };

    struct Fsr4InputsKey
    {
        int activeModel = -1;
        uint32_t contextFlags = 0;
        uint32_t dispatchFlags = 0;
        Fsr4ResourceKey res[5] {};
        bool valid = false;
        bool operator==(const Fsr4InputsKey&) const = default;
    };

    Fsr4InputsKey _lastFsr4InputsKey {};

  protected:
    bool InitFFX(const NVSDK_NGX_Parameter* InParameters);

    // From IFeature_Vk
    bool InitInternal(VkCommandBuffer InCmdList, NVSDK_NGX_Parameter* InParameters) override;
    bool EvaluateInternal(VkCommandBuffer InCmdBuffer, NVSDK_NGX_Parameter* InParameters) override;

  public:
    FFXFeatureVk(unsigned int InHandleId, NVSDK_NGX_Parameter* InParameters, const std::string& customUpscaler = "");

    feature_version Version() override { return FFXFeature::Version(); }
    Upscaler GetUpscalerType() const final { return Upscaler::FFX; }
    API Api() const override { return IFeature_Vk::Api(); }
    std::optional<double> ReadUpscalerTime(void* unused) override { return IFeature_Vk::ReadUpscalerTime(unused); };
    void ReadDetailedGpuTimes(void* unused, std::vector<DetailedGpuTime>& detailedGpuTimes) override
    {
        return IFeature_Vk::ReadDetailedGpuTimes(unused, detailedGpuTimes);
    };

    bool IsWithDx12() final { return false; }

    ~FFXFeatureVk()
    {
        if (State::Instance().isShuttingDown)
            return;

        if (_context != nullptr && _ffx != nullptr)
            _ffx->DestroyContext(&_context, NULL);
    }
};
