#include "../../xrEngine/stdafx.h"
#include "R5FontRender.h"

#include "../../xrEngine/GameFont.h"
#include "R5UIState.h"
#include "R5VulkanCore.h"

#include <limits>

extern ENGINE_API BOOL g_bRendering;
extern ENGINE_API Fvector2 g_current_font_scale;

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

bool R5FontBinding::installed() const noexcept
{
    return xray::render::r5::valid_handle_value(pipeline) &&
        xray::render::r5::valid_handle_value(texture) && atlas_width != 0 && atlas_height != 0;
}

R5FontRender::R5FontRender(xray::render::r5::VulkanCore& core,
    xray::render::r5::UiState& ui_state, const R5FontBinding& binding) noexcept
    : core_(&core), ui_state_(&ui_state), binding_(&binding)
{
}

void R5FontRender::Initialize(LPCSTR shader, LPCSTR texture)
{
    R_ASSERT2(shader && shader[0], "R5 font renderer requires a shader name");
    R_ASSERT2(texture && texture[0], "R5 font renderer requires a texture name");
    initialized_ = shader && shader[0] && texture && texture[0];
    shader_identity_ = shader ? shader : "";
    texture_identity_ = texture ? texture : "";
}

void R5FontRender::append_glyph(float left, float top, float right, float bottom,
    float u0, float v0, float u1, float v1, u32 top_color, u32 bottom_color)
{
    R_ASSERT2(vertices_.size() <= std::numeric_limits<u32>::max() - 4u,
        "R5 font vertex scratch exceeded 32-bit indexing");
    const u32 base = static_cast<u32>(vertices_.size());
    vertices_.push_back({ { left, bottom, 0.0f, 1.0f }, bottom_color, { u0, v1 } });
    vertices_.push_back({ { left, top, 0.0f, 1.0f }, top_color, { u0, v0 } });
    vertices_.push_back({ { right, bottom, 0.0f, 1.0f }, bottom_color, { u1, v1 } });
    vertices_.push_back({ { right, top, 0.0f, 1.0f }, top_color, { u1, v0 } });
    indices_.push_back(base + 0);
    indices_.push_back(base + 1);
    indices_.push_back(base + 2);
    indices_.push_back(base + 2);
    indices_.push_back(base + 1);
    indices_.push_back(base + 3);
}

void R5FontRender::OnRender(CGameFont& owner)
{
    R_ASSERT2(initialized_, "R5 font renderer must be initialized before rendering");
    if (!initialized_)
    {
        FATAL("R5 font renderer was used before Initialize");
        return;
    }
    R_ASSERT2(g_bRendering, "R5 font rendering requires an active render frame");
    if (!g_bRendering)
    {
        FATAL("R5 font rendering requires an active render frame");
        return;
    }
    if (!binding_ || !binding_->installed())
    {
        FATAL("R5 font canonical pipeline/atlas binding is not installed; queued text was retained");
        return;
    }
    if (!ui_state_ || ui_state_->extent.width == 0 || ui_state_->extent.height == 0)
    {
        FATAL("R5 font UI extent is empty; queued text was retained");
        return;
    }

    owner.vTS.set(static_cast<int>(binding_->atlas_width), static_cast<int>(binding_->atlas_height));
    owner.fTCHeight = owner.fHeight / static_cast<float>(owner.vTS.y);
    owner.uFlags |= CGameFont::fsValid;

    for (u32 string_index = 0; string_index < owner.strings.size();)
    {
        u32 count = 1;
        u32 length = owner.smart_strlen(owner.strings[string_index].string);
        while (string_index + count < owner.strings.size())
        {
            const u32 next_length = owner.smart_strlen(owner.strings[string_index + count].string);
            if (next_length + length >= MAX_MB_CHARS)
                break;
            ++count;
            length += next_length;
        }

        vertices_.clear();
        indices_.clear();
        vertices_.reserve(static_cast<size_t>(length) * 4u);
        indices_.reserve(static_cast<size_t>(length) * 6u);

        const u32 last = string_index + count;
        for (; string_index < last; ++string_index)
        {
            CGameFont::String& queued = owner.strings[string_index];
            const bool multibyte = owner.IsMultibyte() != FALSE;
            const int len = multibyte ?
                mbhMulti2Wide(wide_scratch_.data(), nullptr, MAX_MB_CHARS, queued.string) :
                xr_strlen(queued.string);
            if (!len)
                continue;

            float x = static_cast<float>(iFloor(queued.x));
            float y = static_cast<float>(iFloor(queued.y));
            const float height = queued.height * g_current_font_scale.y;
            float y2 = y + height;
            float size = 0.0f;
            if (queued.align)
                size = multibyte ? owner.SizeOf_(wide_scratch_.data()) : owner.SizeOf_(queued.string);

            switch (queued.align)
            {
            case CGameFont::alCenter:
                x -= iFloor(size * 0.5f) * g_current_font_scale.x;
                break;
            case CGameFont::alRight:
                x -= iFloor(size);
                break;
            default:
                break;
            }

            u32 top_color = queued.c;
            u32 bottom_color = queued.c;
            if (owner.uFlags & CGameFont::fsGradient)
            {
                bottom_color = color_rgba(color_get_R(top_color) / 2, color_get_G(top_color) / 2,
                    color_get_B(top_color) / 2, color_get_A(top_color));
            }
            top_color = engine_argb_to_rgba8(top_color);
            bottom_color = engine_argb_to_rgba8(bottom_color);

            // Match the current dxFontRender Vulkan-relevant DX10/DX11 convention: transformed
            // vertices carry the historical fake half-pixel offset.
            x -= 0.5f;
            y -= 0.5f;
            y2 -= 0.5f;

            for (int glyph = 0; glyph < len; ++glyph)
            {
                const wide_char character = multibyte ? wide_scratch_[1 + glyph] :
                    static_cast<wide_char>(static_cast<u8>(queued.string[glyph]));
                const Fvector metrics = owner.GetCharTC(character);
                const float scaled_width = metrics.z * g_current_font_scale.x;
                const float texture_width = metrics.z / static_cast<float>(owner.vTS.x);

                if (!fis_zero(metrics.z))
                {
                    const float u0 = metrics.x / static_cast<float>(owner.vTS.x);
                    const float v0 = metrics.y / static_cast<float>(owner.vTS.y);
                    append_glyph(x, y, x + scaled_width, y2, u0, v0,
                        u0 + texture_width, v0 + owner.fTCHeight, top_color, bottom_color);
                }

                x += scaled_width * owner.vInterval.x;
                if (multibyte)
                {
                    x -= 2.0f;
                    if (IsNeedSpaceCharacter(character))
                        x += owner.fXStep;
                }
            }
        }

        if (vertices_.empty())
            continue;

        xray::render::r5::UiDraw draw;
        draw.pipeline = binding_->pipeline;
        draw.texture = binding_->texture;
        draw.topology = xray::render::r5::UiTopology::TriangleList;
        draw.scissor = ui_state_->effective_scissor();
        draw.vertices = vertices_.data();
        draw.vertex_count = vertices_.size();
        draw.indices = indices_.data();
        draw.index_count = indices_.size();
        if (!core_->record_ui_draw(draw))
        {
            FATAL("R5 font UI draw submission failed; queued text was retained");
            return;
        }
    }
}

LPCSTR R5FontRender::shader_identity() const noexcept { return shader_identity_.c_str(); }
LPCSTR R5FontRender::texture_identity() const noexcept { return texture_identity_.c_str(); }
