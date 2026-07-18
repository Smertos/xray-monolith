#include "../../xrEngine/stdafx.h"
#include "R5ApplicationRender.h"

#include "R5VulkanCore.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr LPCSTR BootstrapUiShader = "r5_bootstrap/ui";

u32 rgba8(u32 red, u32 green, u32 blue, u32 alpha = 255) noexcept
{
    return red | (green << 8) | (blue << 16) | (alpha << 24);
}
} // namespace

R5ApplicationRender::R5ApplicationRender(
    xray::render::r5::VulkanCore& core, R5LoadingProgressReader progress_reader) noexcept
    : m_core(&core), m_progress_reader(progress_reader), m_background(core), m_progress(core), m_decoration(core)
{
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

    R_ASSERT2(r5_source->m_core == m_core, "R5ApplicationRender cannot copy between Vulkan cores");
    if (r5_source->m_core != m_core)
    {
        destroy_loading_shaders();
        return;
    }

    m_progress_reader = r5_source->m_progress_reader;
    m_level_logo_name = r5_source->m_level_logo_name;
    if (r5_source->m_loading)
        LoadBegin();
    else
        destroy_loading_shaders();
}

void R5ApplicationRender::LoadBegin()
{
    destroy_loading_shaders();
    m_background.create(BootstrapUiShader, "r5_bootstrap/loading_background", true);
    m_progress.create(BootstrapUiShader, "r5_bootstrap/loading_progress", true);
    m_decoration.create(BootstrapUiShader, "r5_bootstrap/loading_decoration", true);
    m_loading = m_background.inited() && m_progress.inited() && m_decoration.inited();
    R_ASSERT2(m_loading, "R5 bootstrap loading resources failed to initialize");
}

void R5ApplicationRender::destroy_loading_shaders()
{
    m_background.release();
    m_progress.release();
    m_decoration.release();
    m_loading = false;
}

void R5ApplicationRender::setLevelLogo(LPCSTR logo_name)
{
    // Canonical content remains owned by the future ResourceStore bridge. Retain the identity so
    // it survives application lifecycle/copy operations, but do not resolve or substitute it.
    m_level_logo_name = logo_name ? logo_name : "";
}

void R5ApplicationRender::load_draw_internal(CApplication& owner)
{
    if (!m_loading || !m_background.inited() || !m_progress.inited() || !m_decoration.inited())
        return;

    const auto extent = m_core->extent();
    if (extent.width == 0 || extent.height == 0)
        return;

    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    draw_quad(m_background, 0.0f, 0.0f, width, height);

    const float safe = std::max(12.0f, std::min(width, height) * 0.035f);
    const float bar_height = std::max(6.0f, height * 0.012f);
    const float bar_left = safe;
    const float bar_right = std::max(bar_left, width - safe);
    const float bar_bottom = std::max(safe + bar_height, height - safe);
    const float bar_top = bar_bottom - bar_height;

    draw_quad(m_decoration, bar_left - 3.0f, bar_top - 3.0f, bar_right + 3.0f, bar_bottom + 3.0f,
        rgba8(75, 151, 165, 150));

    float progress = 0.0f;
    if (m_progress_reader)
        progress = m_progress_reader(owner);
    else
        Msg("! R5 loading progress reader is not integrated; drawing an honest zero-progress state");
    if (!std::isfinite(progress))
        progress = 0.0f;
    progress = std::clamp(progress, 0.0f, 1.0f);

    if (progress > 0.0f)
    {
        const float progress_right = bar_left + (bar_right - bar_left) * progress;
        draw_quad(m_progress, bar_left, bar_top, progress_right, bar_bottom,
            0xffffffffu, 0.0f, 0.0f, progress, 1.0f);
    }

    const float mark = std::max(16.0f, std::min(width, height) * 0.045f);
    draw_quad(m_decoration, safe, safe, safe + mark, safe + mark, rgba8(80, 190, 205, 180));
    draw_quad(m_decoration, width - safe - mark, safe, width - safe, safe + mark,
        rgba8(80, 190, 205, 180), 1.0f, 0.0f, 0.0f, 1.0f);

    // Loading header/tip text is intentionally omitted until R5 owns real glyph rendering.
}

void R5ApplicationRender::KillHW()
{
    destroy_loading_shaders();
}

LPCSTR R5ApplicationRender::retained_level_logo() const noexcept
{
    return m_level_logo_name.c_str();
}

bool R5ApplicationRender::draw_quad(R5UIShader& shader, float left, float top, float right, float bottom,
    u32 color, float u0, float v0, float u1, float v1) noexcept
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
    const auto extent = m_core->extent();

    xray::render::r5::UiDraw draw;
    draw.pipeline = shader.bootstrap_pipeline(xray::render::r5::UiTopology::TriangleList);
    draw.texture = shader.texture();
    draw.topology = xray::render::r5::UiTopology::TriangleList;
    draw.scissor = { 0, 0, extent.width, extent.height };
    draw.vertices = vertices.data();
    draw.vertex_count = vertices.size();
    draw.indices = indices.data();
    draw.index_count = indices.size();
    return m_core->record_ui_draw(draw);
}

IApplicationRender* create_r5_application_render(
    xray::render::r5::VulkanCore& core, R5LoadingProgressReader progress_reader)
{
    R_ASSERT2(progress_reader, "R5 application renderer requires a CApplication progress reader");
    return xr_new<R5ApplicationRender>(core, progress_reader);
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
