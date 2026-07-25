#include "../../xrEngine/stdafx.h"
#include "R5RenderTarget.h"

#include "R5RenderDeviceRender.h"

R5RenderTarget::R5RenderTarget(R5RenderDeviceRender& device) noexcept : m_device(device)
{
    m_color_base = color_rgba(127, 127, 127, 0);
    m_color_gray = color_rgba(85, 85, 85, 0);
    m_color_add.set(0.f, 0.f, 0.f);
}

void R5RenderTarget::set_blur(float value) { m_blur = value; }
void R5RenderTarget::set_gray(float value) { m_gray = value; }
void R5RenderTarget::set_duality_h(float value) { m_duality_h = _abs(value); }
void R5RenderTarget::set_duality_v(float value) { m_duality_v = _abs(value); }
void R5RenderTarget::set_noise(float value) { m_noise = value; }
void R5RenderTarget::set_noise_scale(float value) { m_noise_scale = value; }
void R5RenderTarget::set_noise_fps(float value) { m_noise_fps = _abs(value) + EPS_S; }
void R5RenderTarget::set_color_base(u32 value) { m_color_base = value; }
void R5RenderTarget::set_color_gray(u32 value) { m_color_gray = value; }
void R5RenderTarget::set_color_add(const Fvector& value) { m_color_add = value; }
u32 R5RenderTarget::get_width() { return m_device.render_target_width(); }
u32 R5RenderTarget::get_height() { return m_device.render_target_height(); }
void R5RenderTarget::set_cm_imfluence(float value) { m_color_map_influence = value; }
void R5RenderTarget::set_cm_interpolate(float value) { m_color_map_interpolate = value; }
void R5RenderTarget::set_cm_textures(const shared_str& texture0, const shared_str& texture1)
{
    m_color_map_texture0 = texture0;
    m_color_map_texture1 = texture1;
}
