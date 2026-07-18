#include "../../xrEngine/stdafx.h"
#include "R5RenderFactory.h"

#include "R5ApplicationRender.h"
#include "R5FontRender.h"
#include "R5StatsRender.h"
#include "R5UIShader.h"
#include "R5UIState.h"

namespace
{
void unsupported(const char* product)
{
    string256 message;
    xr_sprintf(message, "R5 renderer factory does not support %s", product);
    FATAL(message);
}
}

R5RenderFactory::R5RenderFactory(xray::render::r5::VulkanCore& core,
    xray::render::r5::UiState& ui_state, LoadingProgressReader progress_reader) noexcept
    : core_(core), ui_state_(ui_state), progress_reader_(progress_reader)
{
    R_ASSERT2(progress_reader_, "R5 render factory requires a loading-progress reader");
}

#define R5_UNSUPPORTED_FACTORY_PRODUCT(Class) \
    I##Class* R5RenderFactory::Create##Class() \
    { \
        unsupported(#Class); \
        return nullptr; \
    } \
    void R5RenderFactory::Destroy##Class(I##Class*) \
    { \
        unsupported(#Class); \
    }

#ifndef _EDITOR
R5_UNSUPPORTED_FACTORY_PRODUCT(UISequenceVideoItem)
R5_UNSUPPORTED_FACTORY_PRODUCT(StatGraphRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(ConsoleRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(RenderDeviceRender)
#ifdef DEBUG
R5_UNSUPPORTED_FACTORY_PRODUCT(ObjectSpaceRender)
#endif
R5_UNSUPPORTED_FACTORY_PRODUCT(WallMarkArray)
R5_UNSUPPORTED_FACTORY_PRODUCT(FlareRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(ThunderboltRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(ThunderboltDescRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(RainRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(LensFlareRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(ImGuiRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(EnvironmentRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(EnvDescriptorMixerRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(EnvDescriptorRender)

IUIShader* R5RenderFactory::CreateUIShader()
{
    IUIShader* shader = create_r5_ui_shader(core_);
    R_ASSERT2(shader, "R5 UI shader creation failed");
    return shader;
}

void R5RenderFactory::DestroyUIShader(IUIShader* object)
{
    destroy_r5_ui_shader(object);
}

IApplicationRender* R5RenderFactory::CreateApplicationRender()
{
    IApplicationRender* application = create_r5_application_render(core_, progress_reader_);
    R_ASSERT2(application, "R5 application renderer creation failed");
    return application;
}

void R5RenderFactory::DestroyApplicationRender(IApplicationRender* object)
{
    destroy_r5_application_render(object);
}

IStatsRender* R5RenderFactory::CreateStatsRender()
{
    return xr_new<R5StatsRender>();
}

void R5RenderFactory::DestroyStatsRender(IStatsRender* object)
{
    R5StatsRender* stats = dynamic_cast<R5StatsRender*>(object);
    R_ASSERT2(stats, "R5 render factory received a foreign IStatsRender");
    if (!stats)
        FATAL("R5 render factory received a foreign IStatsRender");
    xr_delete(stats);
}
#endif

void R5RenderFactory::InstallFontBinding(xray::render::r5::UiPipelineHandle pipeline,
    xray::render::r5::TextureHandle texture, u32 atlas_width, u32 atlas_height) noexcept
{
    R_ASSERT2(xray::render::r5::valid_handle_value(pipeline),
        "R5 font binding requires an explicit live UI pipeline handle");
    R_ASSERT2(xray::render::r5::valid_handle_value(texture),
        "R5 font binding requires an explicit live texture handle");
    R_ASSERT2(atlas_width != 0 && atlas_height != 0,
        "R5 font binding requires non-zero atlas dimensions");
    if (!xray::render::r5::valid_handle_value(pipeline) ||
        !xray::render::r5::valid_handle_value(texture) || atlas_width == 0 || atlas_height == 0)
    {
        return;
    }

    font_binding_ = { pipeline, texture, atlas_width, atlas_height };
}

void R5RenderFactory::ClearFontBinding() noexcept
{
    font_binding_ = {};
}

IFontRender* R5RenderFactory::CreateFontRender()
{
    return xr_new<R5FontRender>(core_, ui_state_, font_binding_);
}

void R5RenderFactory::DestroyFontRender(IFontRender* object)
{
    R5FontRender* font = dynamic_cast<R5FontRender*>(object);
    R_ASSERT2(font, "R5 render factory received a foreign IFontRender");
    if (!font)
        FATAL("R5 render factory received a foreign IFontRender");
    xr_delete(font);
}

#undef R5_UNSUPPORTED_FACTORY_PRODUCT
