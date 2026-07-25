#pragma once

#include "../../xrEngine/Render.h"

class R5RenderDeviceRender;

class R5RenderTarget final : public IRender_Target
{
public:
    explicit R5RenderTarget(R5RenderDeviceRender& device) noexcept;

    void set_blur(float) override;
    void set_gray(float) override;
    void set_duality_h(float) override;
    void set_duality_v(float) override;
    void set_noise(float) override;
    void set_noise_scale(float) override;
    void set_noise_fps(float) override;
    void set_color_base(u32) override;
    void set_color_gray(u32) override;
    void set_color_add(const Fvector&) override;
    u32 get_width() override;
    u32 get_height() override;
    void set_cm_imfluence(float) override;
    void set_cm_interpolate(float) override;
    void set_cm_textures(const shared_str&, const shared_str&) override;

private:
    R5RenderDeviceRender& m_device;
    float m_blur = 0.f;
    float m_gray = 0.f;
    float m_duality_h = 0.f;
    float m_duality_v = 0.f;
    float m_noise = 0.f;
    float m_noise_scale = 1.f;
    float m_noise_fps = 25.f;
    u32 m_color_base = 0;
    u32 m_color_gray = 0;
    Fvector m_color_add;
    float m_color_map_influence = 0.f;
    float m_color_map_interpolate = 0.f;
    shared_str m_color_map_texture0;
    shared_str m_color_map_texture1;
};
