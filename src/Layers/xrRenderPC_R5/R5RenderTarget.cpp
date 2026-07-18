#include "../../xrEngine/stdafx.h"
#include "R5RenderTarget.h"

#include "R5RenderDeviceRender.h"

namespace
{
void unsupported(const char* operation)
{
    string256 message;
    xr_sprintf(message, "R5 render target does not support %s", operation);
    FATAL(message);
}
} // namespace

R5RenderTarget::R5RenderTarget(R5RenderDeviceRender& device) noexcept : m_device(device) {}

void R5RenderTarget::set_blur(float) { unsupported("set_blur"); }
void R5RenderTarget::set_gray(float) { unsupported("set_gray"); }
void R5RenderTarget::set_duality_h(float) { unsupported("set_duality_h"); }
void R5RenderTarget::set_duality_v(float) { unsupported("set_duality_v"); }
void R5RenderTarget::set_noise(float) { unsupported("set_noise"); }
void R5RenderTarget::set_noise_scale(float) { unsupported("set_noise_scale"); }
void R5RenderTarget::set_noise_fps(float) { unsupported("set_noise_fps"); }
void R5RenderTarget::set_color_base(u32) { unsupported("set_color_base"); }
void R5RenderTarget::set_color_gray(u32) { unsupported("set_color_gray"); }
void R5RenderTarget::set_color_add(const Fvector&) { unsupported("set_color_add"); }
u32 R5RenderTarget::get_width() { return m_device.render_target_width(); }
u32 R5RenderTarget::get_height() { return m_device.render_target_height(); }
void R5RenderTarget::set_cm_imfluence(float) { unsupported("set_cm_imfluence"); }
void R5RenderTarget::set_cm_interpolate(float) { unsupported("set_cm_interpolate"); }
void R5RenderTarget::set_cm_textures(const shared_str&, const shared_str&) { unsupported("set_cm_textures"); }
