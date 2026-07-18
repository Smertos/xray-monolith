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
};
