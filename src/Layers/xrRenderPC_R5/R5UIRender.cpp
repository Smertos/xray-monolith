#include "../../xrEngine/stdafx.h"
#include "R5UIRender.h"

#include "R5UIShader.h"
#include "R5VulkanCore.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace
{
u32 engine_argb_to_rgba8(u32 color) noexcept
{
    const u32 alpha = (color >> 24) & 0xffu;
    const u32 red = (color >> 16) & 0xffu;
    const u32 green = (color >> 8) & 0xffu;
    const u32 blue = color & 0xffu;
    return red | (green << 8) | (blue << 16) | (alpha << 24);
}
} // namespace

R5UIRender::R5UIRender(
    xray::render::r5::VulkanCore& core, xray::render::r5::UiState& state) noexcept
    : m_core(&core), m_state(&state)
{
    m_world.identity();
}

void R5UIRender::CreateUIGeom()
{
    if (m_geometry_created)
        return;
    m_geometry_created = true;
    reset_primitive();
}

void R5UIRender::DestroyUIGeom()
{
    if (!m_geometry_created)
        return;
    reset_primitive();
    m_texture = {};
    m_texture_width = 0;
    m_texture_height = 0;
    m_shader_bound = false;
    m_geometry_created = false;
    m_state->set_scissor(false);
    m_alpha_ref = 0;
    m_world.identity();
    m_cull_mode = cmNONE;
}

void R5UIRender::SetShader(IUIShader& shader)
{
    auto* r5_shader = dynamic_cast<R5UIShader*>(&shader);
    R_ASSERT2(r5_shader, "R5UIRender can only bind R5UIShader");
    R_ASSERT2(!r5_shader || r5_shader->inited(), "R5UIRender cannot bind an uninitialized shader");
    m_texture = {};
    m_texture_width = 0;
    m_texture_height = 0;
    m_shader_bound = false;
    if (!r5_shader || !r5_shader->inited())
        return;

    m_texture = r5_shader->texture();
    m_texture_width = r5_shader->width();
    m_texture_height = r5_shader->height();
    m_shader_bound = true;
}

void R5UIRender::SetAlphaRef(int aref)
{
    m_alpha_ref = std::clamp(aref, 0, 255);
}

void R5UIRender::SetScissor(Irect* rect)
{
    if (!rect)
    {
        m_state->set_scissor(false);
        return;
    }

    const s64 left = std::max<s64>(0, rect->x1);
    const s64 top = std::max<s64>(0, rect->y1);
    const s64 right = std::max<s64>(left, rect->x2);
    const s64 bottom = std::max<s64>(top, rect->y2);
    m_state->set_scissor(true, {
        static_cast<s32>(std::min<s64>(left, std::numeric_limits<s32>::max())),
        static_cast<s32>(std::min<s64>(top, std::numeric_limits<s32>::max())),
        static_cast<u32>(std::min<s64>(right - left, std::numeric_limits<u32>::max())),
        static_cast<u32>(std::min<s64>(bottom - top, std::numeric_limits<u32>::max())),
    });
}

void R5UIRender::GetActiveTextureResolution(Fvector2& resolution)
{
    xray::render::r5::SampledImageInfo info;
    if (!m_shader_bound || !m_core->sampled_image_info(m_texture, info))
    {
        resolution.set(0.0f, 0.0f);
        return;
    }
    m_texture_width = info.width;
    m_texture_height = info.height;
    resolution.set(static_cast<float>(m_texture_width), static_cast<float>(m_texture_height));
}

void R5UIRender::PushPoint(float x, float y, float z, u32 color, float u, float v)
{
    R_ASSERT2(m_primitive_type != ptNone && m_point_type == pttTL,
        "R5 UI PushPoint requires an active transformed-lit primitive");
    R_ASSERT2(m_vertices.size() < m_max_vertices, "R5 UI primitive exceeded its declared vertex capacity");
    if (m_primitive_type == ptNone || m_point_type != pttTL || m_vertices.size() >= m_max_vertices)
        return;

    // The caller's coordinates already include the engine's historical half-pixel convention.
    // R5 stores them verbatim and lets the core map framebuffer pixels to clip space once.
    xray::render::r5::VertexTL vertex;
    vertex.position[0] = x;
    vertex.position[1] = y;
    vertex.position[2] = z;
    vertex.position[3] = 1.0f;
    vertex.color = engine_argb_to_rgba8(color);
    vertex.texcoord[0] = u;
    vertex.texcoord[1] = v;
    m_vertices.push_back(vertex);
}

void R5UIRender::StartPrimitive(u32 max_vertices, ePrimitiveType primitive_type, ePointType point_type)
{
    R_ASSERT2(m_geometry_created, "R5 UI geometry must be created before drawing");
    R_ASSERT2(m_primitive_type == ptNone, "R5 UI primitive is already active");
    R_ASSERT2(valid_primitive(primitive_type, point_type), "Unsupported R5 UI primitive/point combination");
    if (!m_geometry_created || m_primitive_type != ptNone || !valid_primitive(primitive_type, point_type))
        return;

    m_max_vertices = max_vertices;
    m_primitive_type = primitive_type;
    m_point_type = point_type;
    m_vertices.clear();
    m_indices.clear();
    m_vertices.reserve(max_vertices);
}

void R5UIRender::FlushPrimitive()
{
    R_ASSERT2(m_primitive_type != ptNone, "R5 UI has no active primitive to flush");
    if (m_primitive_type == ptNone)
        return;

    xray::render::r5::SampledImageInfo texture_info;
    if (!m_shader_bound || !m_core->sampled_image_info(m_texture, texture_info))
    {
        Msg("! R5 UI draw rejected because no live bootstrap texture is bound");
        reset_primitive();
        return;
    }

    build_indices();
    if (m_indices.empty())
    {
        reset_primitive();
        return;
    }

    if (m_state->extent.width == 0 || m_state->extent.height == 0)
    {
        Msg("! R5 UI draw rejected because the published UI extent is empty");
        reset_primitive();
        return;
    }

    const xray::render::r5::UiTopology primitive_topology = topology();

    xray::render::r5::UiDraw draw;
    draw.pipeline = m_core->bootstrap_ui_pipeline(primitive_topology);
    draw.texture = m_texture;
    draw.topology = primitive_topology;
    draw.scissor = m_state->effective_scissor();
    draw.vertices = m_vertices.data();
    draw.vertex_count = m_vertices.size();
    draw.indices = m_indices.data();
    draw.index_count = m_indices.size();

    if (!m_core->record_ui_draw(draw))
        Msg("! R5 UI core rejected a %u-vertex draw", static_cast<u32>(m_vertices.size()));
    reset_primitive();
}

LPCSTR R5UIRender::UpdateShaderName(LPCSTR texture_name, LPCSTR shader_name)
{
    // Movie probing belongs to ResourceStore/VFS integration. Never probe FS or silently replace
    // a canonical name with a bootstrap shader.
    if (texture_name && std::strncmp(texture_name, "r5_bootstrap/", 13) == 0)
        return "r5_bootstrap/ui";
    return shader_name;
}

void R5UIRender::CacheSetXformWorld(const Fmatrix& matrix)
{
    // Retained for compatibility. TL inputs are already transformed and are intentionally not
    // transformed a second time by the bootstrap UI pipeline.
    m_world = matrix;
}

void R5UIRender::CacheSetCullMode(CullMode mode)
{
    // Retained for compatibility. The current R5 UI core is deliberately no-cull.
    R_ASSERT2(mode == cmNONE || mode == cmCW || mode == cmCCW, "Invalid R5 UI cull mode");
    m_cull_mode = mode;
}

bool R5UIRender::valid_primitive(ePrimitiveType primitive_type, ePointType point_type) const noexcept
{
    if (point_type != pttTL)
        return false;
    return primitive_type == ptTriList || primitive_type == ptTriStrip ||
        primitive_type == ptLineList || primitive_type == ptLineStrip;
}

xray::render::r5::UiTopology R5UIRender::topology() const noexcept
{
    switch (m_primitive_type)
    {
    case ptTriList: return xray::render::r5::UiTopology::TriangleList;
    case ptTriStrip: return xray::render::r5::UiTopology::TriangleStrip;
    case ptLineList: return xray::render::r5::UiTopology::LineList;
    case ptLineStrip: return xray::render::r5::UiTopology::LineStrip;
    default: return xray::render::r5::UiTopology::TriangleList;
    }
}

void R5UIRender::build_indices()
{
    const u32 count = static_cast<u32>(m_vertices.size());
    u32 usable = count;
    switch (m_primitive_type)
    {
    case ptTriList: usable -= usable % 3; break;
    case ptLineList: usable -= usable % 2; break;
    case ptTriStrip:
        if (usable < 3)
            usable = 0;
        break;
    case ptLineStrip:
        if (usable < 2)
            usable = 0;
        break;
    default: usable = 0; break;
    }

    m_indices.resize(usable);
    for (u32 index = 0; index < usable; ++index)
        m_indices[index] = index;
}

void R5UIRender::reset_primitive() noexcept
{
    m_vertices.clear();
    m_indices.clear();
    m_primitive_type = ptNone;
    m_point_type = pttNone;
    m_max_vertices = 0;
}

IUIRender* create_r5_ui_render(
    xray::render::r5::VulkanCore& core, xray::render::r5::UiState& state)
{
    return xr_new<R5UIRender>(core, state);
}

void destroy_r5_ui_render(IUIRender*& renderer) noexcept
{
    auto* concrete = dynamic_cast<R5UIRender*>(renderer);
    R_ASSERT2(!renderer || concrete, "R5 UI renderer destroy received a foreign implementation");
    if (!concrete)
        return;
    renderer = nullptr;
    xr_delete(concrete);
}
