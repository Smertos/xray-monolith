#ifdef XR_MODULES
#include <math.h>
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/vulkan.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine;
import xr.engine9;
import xr.r5.pure3;
import xr.r52;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5ApplicationRender.h"

#include "../../xrEngine/GameFont.h"
#include "../../xrEngine/x_ray.h"
#include "R5VulkanCore.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr LPCSTR LoadingShader = "hud\\default";
constexpr LPCSTR LoadingAtlas = "ui\\ui_actor_loadgame_screen";
constexpr LPCSTR LoadingSidePanels = "ui\\ui_actor_widescreen_sidepanels";

float normalized(float pixel, u32 dimension) noexcept
{
    return dimension == 0 ? 0.0f : pixel / static_cast<float>(dimension);
}

bool loading_text_separator(char value) noexcept
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n' ||
        value == ',' || value == '.' || value == ':' || value == '!';
}

void draw_multiline_text(CGameFont& font, float target_width, LPCSTR text)
{
    if (!text || !text[0])
        return;

    std::string line;
    float line_width = 0.0f;
    for (LPCSTR cursor = text; *cursor;)
    {
        const LPCSTR token_begin = cursor;
        while (*cursor && !loading_text_separator(*cursor))
            ++cursor;
        if (*cursor)
            ++cursor;

        const std::string token(token_begin, cursor);
        const float token_width = font.SizeOf_(token.c_str());
        if (!line.empty() && line_width + token_width > target_width)
        {
            font.OutNext("%s", line.c_str());
            line.clear();
            line_width = 0.0f;
        }
        line.append(token);
        line_width += token_width;
    }

    if (!line.empty())
        font.OutNext("%s", line.c_str());
}
} // namespace

R5ApplicationRender::R5ApplicationRender(
    R5UiResourceStore* resources, R5LoadingProgressReader progress_reader) noexcept
    : resources_(resources), progress_reader_(progress_reader), loading_atlas_(resources),
      side_panels_(resources), level_logo_(resources)
{
    R_ASSERT2(resources_, "R5 application renderer requires a UI resource store");
}

R5ApplicationRender::~R5ApplicationRender()
{
    destroy_loading_shaders();
}

void R5ApplicationRender::Copy(IApplicationRender& source)
{
    auto* r5_source = dynamic_cast<R5ApplicationRender*>(&source);
    R_ASSERT2(r5_source, "R5ApplicationRender can only copy another R5ApplicationRender");
    if (!r5_source || r5_source == this)
        return;
    R_ASSERT2(r5_source->resources_ == resources_, "R5ApplicationRender cannot copy between resource stores");
    if (r5_source->resources_ != resources_)
    {
        destroy_loading_shaders();
        return;
    }

    progress_reader_ = r5_source->progress_reader_;
    level_logo_name_ = r5_source->level_logo_name_;
    if (r5_source->loading_)
        LoadBegin();
    else
        destroy_loading_shaders();
}

void R5ApplicationRender::LoadBegin()
{
    loading_atlas_.release();
    side_panels_.release();
    level_logo_.release();

    loading_atlas_.create(LoadingShader, LoadingAtlas, false);
    side_panels_.create(LoadingShader, LoadingSidePanels, false);
    loading_ = loading_atlas_.inited() && side_panels_.inited();
    R_ASSERT2(loading_, "R5 canonical loading resources failed to initialize");

    if (loading_ && !level_logo_name_.empty())
        level_logo_.create(LoadingShader, level_logo_name_.c_str(), false);
}

void R5ApplicationRender::destroy_loading_shaders()
{
    level_logo_.release();
    side_panels_.release();
    loading_atlas_.release();
    loading_ = false;
}

void R5ApplicationRender::setLevelLogo(LPCSTR logo_name)
{
    level_logo_.release();
    level_logo_name_ = logo_name ? logo_name : "";
    if (loading_ && !level_logo_name_.empty())
    {
        level_logo_.create(LoadingShader, level_logo_name_.c_str(), false);
        R_ASSERT2(level_logo_.inited(), "R5 canonical level loading logo failed to initialize");
    }
}

void R5ApplicationRender::load_draw_internal(CApplication& owner)
{
    if (!loading_ || !loading_atlas_.inited() || !side_panels_.inited())
        return;

    const auto extent = resources_->core().extent();
    if (extent.width == 0 || extent.height == 0)
        return;

    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    const bool widescreen = width / height > 1.34f;
    const bool aspect_16x9 = widescreen && width / height > 1.77f;
    const float widescreen_scale = aspect_16x9 ? 0.75f : 0.8333f;
    const float side_width = widescreen ? (aspect_16x9 ? 171.0f : 102.6f) : 0.0f;
    const float scale_x = width / 1024.0f;
    const float scale_y = height / 768.0f;
    const float offset_x = widescreen ? side_width * widescreen_scale : 0.0f;
    constexpr float half_pixel = -0.5f;

    float progress = progress_reader_ ? progress_reader_(owner) : 0.0f;
    if (!std::isfinite(progress))
        progress = 0.0f;
    progress = std::clamp(progress, 0.0f, 1.0f);

    const float progress_width = (widescreen ? 506.0f * widescreen_scale : 506.0f) * progress;
    if (progress_width > 0.0f)
    {
        const float left = (widescreen ? 260.0f * widescreen_scale + offset_x : 260.0f) * scale_x;
        const float top = 599.0f * scale_y;
        draw_quad(loading_atlas_, left + half_pixel, top + half_pixel,
            left + progress_width * scale_x + half_pixel, 603.0f * scale_y + half_pixel,
            0.0f, normalized(772.0f, loading_atlas_.height()),
            normalized(506.0f * progress, loading_atlas_.width()),
            normalized(776.0f, loading_atlas_.height()));
    }

    const float background_left = offset_x * scale_x + half_pixel;
    const float background_width = (widescreen ? 1024.0f * widescreen_scale : 1024.0f) * scale_x;
    draw_quad(loading_atlas_, background_left, half_pixel,
        background_left + background_width, height + half_pixel,
        0.0f, 0.0f, normalized(1024.0f, loading_atlas_.width()),
        normalized(768.0f, loading_atlas_.height()));

    if (widescreen)
    {
        const float panel_width = side_width * widescreen_scale * scale_x;
        draw_quad(side_panels_, half_pixel, half_pixel, panel_width + half_pixel, height + half_pixel,
            0.0f, 0.0f, normalized(128.0f, side_panels_.width()),
            normalized(768.0f, side_panels_.height()));
        draw_quad(side_panels_, width - panel_width + half_pixel, half_pixel,
            width + half_pixel, height + half_pixel,
            normalized(128.0f, side_panels_.width()), 0.0f,
            normalized(256.0f, side_panels_.width()), normalized(768.0f, side_panels_.height()));
    }

    if (owner.pFontSystem)
    {
        owner.pFontSystem->Clear();
        owner.pFontSystem->SetColor(color_rgba(103, 103, 103, 255));
        owner.pFontSystem->SetAligment(CGameFont::alCenter);
        owner.pFontSystem->OutSet(width * 0.5f, 622.0f * scale_y);
        owner.pFontSystem->OutNext("%s", owner.ls_header);
        owner.pFontSystem->OutNext("");
        owner.pFontSystem->OutNext("%s", owner.ls_tip_number);
        const float target_width = 600.0f * scale_x * (widescreen ? 0.8f : 1.0f);
        draw_multiline_text(*owner.pFontSystem, target_width, owner.ls_tip);
        owner.pFontSystem->OnRender();
    }

    if (level_logo_.inited())
    {
        const float logo_left = offset_x * scale_x + half_pixel;
        const float logo_top = 173.0f * scale_y + half_pixel;
        const float logo_width = (widescreen ? 1024.0f * widescreen_scale : 1024.0f) * scale_x;
        draw_quad(level_logo_, logo_left, logo_top, logo_left + logo_width,
            logo_top + 399.0f * scale_y, 0.0f, 0.0f, 1.0f, 0.77926f);
    }
}

void R5ApplicationRender::KillHW()
{
    destroy_loading_shaders();
}

LPCSTR R5ApplicationRender::retained_level_logo() const noexcept
{
    return level_logo_name_.c_str();
}

bool R5ApplicationRender::draw_quad(R5UIShader& shader, float left, float top, float right, float bottom,
    float u0, float v0, float u1, float v1, u32 color) noexcept
{
    if (!shader.inited() || right <= left || bottom <= top)
        return false;

    const std::array<xray::render::r5::VertexTL, 4> vertices = {
        xray::render::r5::VertexTL{ { left, bottom, 0.0f, 1.0f }, color, { u0, v1 } },
        xray::render::r5::VertexTL{ { left, top, 0.0f, 1.0f }, color, { u0, v0 } },
        xray::render::r5::VertexTL{ { right, bottom, 0.0f, 1.0f }, color, { u1, v1 } },
        xray::render::r5::VertexTL{ { right, top, 0.0f, 1.0f }, color, { u1, v0 } },
    };
    constexpr std::array<u32, 6> indices = { 0, 1, 2, 2, 1, 3 };
    const auto extent = resources_->core().extent();

    xray::render::r5::UiDraw draw;
    draw.pipeline = shader.pipeline(xray::render::r5::UiTopology::TriangleList);
    draw.texture = shader.texture(Device.dwTimeContinual);
    draw.topology = xray::render::r5::UiTopology::TriangleList;
    draw.scissor = { 0, 0, extent.width, extent.height };
    draw.vertices = vertices.data();
    draw.vertex_count = vertices.size();
    draw.indices = indices.data();
    draw.index_count = indices.size();
    return resources_->core().record_ui_draw(draw);
}

IApplicationRender* create_r5_application_render(
    R5UiResourceStore& resources, R5LoadingProgressReader progress_reader)
{
    R_ASSERT2(progress_reader, "R5 application renderer requires a CApplication progress reader");
    return xr_new<R5ApplicationRender>(&resources, progress_reader);
}

void destroy_r5_application_render(IApplicationRender*& renderer) noexcept
{
    auto* concrete = dynamic_cast<R5ApplicationRender*>(renderer);
    R_ASSERT2(!renderer || concrete, "R5 application renderer destroy received a foreign implementation");
    if (!concrete)
        return;
    renderer = nullptr;
    xr_delete(concrete);
}
