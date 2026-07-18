#pragma once

#include "../../Include/xrRender/RenderFactory.h"
#include "R5FontRender.h"

namespace xray::render::r5
{
class VulkanCore;
struct UiState;
}

class CApplication;

class R5RenderFactory final : public IRenderFactory
{
public:
    using LoadingProgressReader = float (*)(const CApplication& application) noexcept;

    R5RenderFactory(xray::render::r5::VulkanCore& core,
        xray::render::r5::UiState& ui_state, LoadingProgressReader progress_reader) noexcept;

    void InstallFontBinding(xray::render::r5::UiPipelineHandle pipeline,
        xray::render::r5::TextureHandle texture, u32 atlas_width, u32 atlas_height) noexcept;
    void ClearFontBinding() noexcept;

#ifndef _EDITOR
    IUISequenceVideoItem* CreateUISequenceVideoItem() override;
    void DestroyUISequenceVideoItem(IUISequenceVideoItem* object) override;
    IUIShader* CreateUIShader() override;
    void DestroyUIShader(IUIShader* object) override;
    IStatGraphRender* CreateStatGraphRender() override;
    void DestroyStatGraphRender(IStatGraphRender* object) override;
    IConsoleRender* CreateConsoleRender() override;
    void DestroyConsoleRender(IConsoleRender* object) override;
    IRenderDeviceRender* CreateRenderDeviceRender() override;
    void DestroyRenderDeviceRender(IRenderDeviceRender* object) override;
#ifdef DEBUG
    IObjectSpaceRender* CreateObjectSpaceRender() override;
    void DestroyObjectSpaceRender(IObjectSpaceRender* object) override;
#endif
    IApplicationRender* CreateApplicationRender() override;
    void DestroyApplicationRender(IApplicationRender* object) override;
    IWallMarkArray* CreateWallMarkArray() override;
    void DestroyWallMarkArray(IWallMarkArray* object) override;
    IStatsRender* CreateStatsRender() override;
    void DestroyStatsRender(IStatsRender* object) override;
    IFlareRender* CreateFlareRender() override;
    void DestroyFlareRender(IFlareRender* object) override;
    IThunderboltRender* CreateThunderboltRender() override;
    void DestroyThunderboltRender(IThunderboltRender* object) override;
    IThunderboltDescRender* CreateThunderboltDescRender() override;
    void DestroyThunderboltDescRender(IThunderboltDescRender* object) override;
    IRainRender* CreateRainRender() override;
    void DestroyRainRender(IRainRender* object) override;
    ILensFlareRender* CreateLensFlareRender() override;
    void DestroyLensFlareRender(ILensFlareRender* object) override;
    IImGuiRender* CreateImGuiRender() override;
    void DestroyImGuiRender(IImGuiRender* object) override;
    IEnvironmentRender* CreateEnvironmentRender() override;
    void DestroyEnvironmentRender(IEnvironmentRender* object) override;
    IEnvDescriptorMixerRender* CreateEnvDescriptorMixerRender() override;
    void DestroyEnvDescriptorMixerRender(IEnvDescriptorMixerRender* object) override;
    IEnvDescriptorRender* CreateEnvDescriptorRender() override;
    void DestroyEnvDescriptorRender(IEnvDescriptorRender* object) override;
#endif
    IFontRender* CreateFontRender() override;
    void DestroyFontRender(IFontRender* object) override;

private:
    xray::render::r5::VulkanCore& core_;
    xray::render::r5::UiState& ui_state_;
    R5FontBinding font_binding_;
    LoadingProgressReader progress_reader_ = nullptr;
};
