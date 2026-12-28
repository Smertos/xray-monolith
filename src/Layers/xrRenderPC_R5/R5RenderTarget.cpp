#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.r52;
import xr.r54;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5RenderTarget.h"

#include "R5RenderDeviceRender.h"
#endif

namespace
{
std::array<float, 3> color_channels(u32 color) noexcept
{
    return {static_cast<float>(color_get_R(color)) / 255.f,
        static_cast<float>(color_get_G(color)) / 255.f,
        static_cast<float>(color_get_B(color)) / 255.f};
}
} // namespace

R5RenderTarget::R5RenderTarget(R5RenderDeviceRender& device) noexcept : m_device(device)
{
}

void R5RenderTarget::set_blur(float value) { m_effects.blur = value; }
void R5RenderTarget::set_gray(float value) { m_effects.gray = value; }
void R5RenderTarget::set_duality_h(float value) { m_effects.duality[0] = _abs(value); }
void R5RenderTarget::set_duality_v(float value) { m_effects.duality[1] = _abs(value); }
void R5RenderTarget::set_noise(float value) { m_effects.noise = value; }
void R5RenderTarget::set_noise_scale(float value) { m_effects.noise_scale = value; }
void R5RenderTarget::set_noise_fps(float value) { m_effects.noise_fps = _abs(value) + EPS_S; }
void R5RenderTarget::set_color_base(u32 value) { m_effects.color_base = color_channels(value); }
void R5RenderTarget::set_color_gray(u32 value) { m_effects.color_gray = color_channels(value); }
void R5RenderTarget::set_color_add(const Fvector& value)
{
    m_effects.color_add = {value.x, value.y, value.z};
}
u32 R5RenderTarget::get_width() { return m_device.render_target_width(); }
u32 R5RenderTarget::get_height() { return m_device.render_target_height(); }
void R5RenderTarget::set_cm_imfluence(float value) { m_effects.color_map_influence = value; }
void R5RenderTarget::set_cm_interpolate(float value) { m_effects.color_map_interpolate = value; }
void R5RenderTarget::set_cm_textures(const shared_str& texture0, const shared_str& texture1)
{
    m_color_maps[0] = texture0;
    m_color_maps[1] = texture1;
}
