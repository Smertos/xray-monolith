#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.r52;
import xr.r56;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5RenderFactory.h"

#include "R5ApplicationRender.h"
#include "R5FontRender.h"
#include "R5StatsRender.h"
#include "R5UIShader.h"
#include "R5UIState.h"
#endif

namespace
{
void unsupported_product(const char* product)
{
    string256 message;
    xr_sprintf(message, "R5 renderer factory does not support %s", product);
    FATAL(message);
}
}

R5RenderFactory::R5RenderFactory(xray::render::r5::VulkanCore& core,
    xray::render::r5::UiState& ui_state, LoadingProgressReader progress_reader) noexcept
    : core_(core), ui_state_(ui_state), resources_(core), progress_reader_(progress_reader)
{
    R_ASSERT2(progress_reader_, "R5 render factory requires a loading-progress reader");
}

#define R5_UNSUPPORTED_FACTORY_PRODUCT(Class) \
    I##Class* R5RenderFactory::Create##Class() \
    { \
        unsupported_product(#Class); \
        return nullptr; \
    } \
    void R5RenderFactory::Destroy##Class(I##Class*) \
    { \
        unsupported_product(#Class); \
    }

R5_UNSUPPORTED_FACTORY_PRODUCT(ConsoleRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(RenderDeviceRender)
R5_UNSUPPORTED_FACTORY_PRODUCT(ImGuiRender)

IUIShader* R5RenderFactory::CreateUIShader()
{
    IUIShader* shader = create_r5_ui_shader(resources_);
    R_ASSERT2(shader, "R5 UI shader creation failed");
    return shader;
}

void R5RenderFactory::DestroyUIShader(IUIShader* object)
{
    destroy_r5_ui_shader(object);
}

IApplicationRender* R5RenderFactory::CreateApplicationRender()
{
    IApplicationRender* application = create_r5_application_render(resources_, progress_reader_);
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

IFontRender* R5RenderFactory::CreateFontRender()
{
    return xr_new<R5FontRender>(&resources_, &ui_state_);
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
