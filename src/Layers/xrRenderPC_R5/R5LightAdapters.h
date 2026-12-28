#pragma once

#ifndef XR_MODULES
#include "R5LightWorld.h"

#include "../../xrCDB/ISpatial.h"
#include "../../xrEngine/Render.h"
#endif

#include <cstdint>

class R5Light : public IRender_Light, public ISpatial
{
public:
    R5Light();
    ~R5Light() override;

    void set_type(LT type) override;
    void set_active(bool active) override;
    bool get_active() override { return active_; }
    void set_shadow(bool shadow) override;
    void set_volumetric(bool volumetric) override
    {
        light_.volumetric = volumetric;
    }
    void set_volumetric_quality(float quality) override;
    void set_volumetric_intensity(float intensity) override;
    void set_volumetric_distance(float distance) override;
    void set_indirect(bool indirect) override;
    void set_position(const Fvector& position, float eps = EPS) override;
    void set_rotation(const Fvector& direction, const Fvector& right,
        float eps = EPS) override;
    void set_cone(float cone) override;
    void set_range(float range) override;
    void set_virtual_size(float size) override;
    void set_texture(LPCSTR texture) override;
    void set_color(const Fcolor& color) override;
    void set_color(float red, float green, float blue) override;
    void set_hud_mode(bool hud) override { light_.hud = hud; }
    bool get_hud_mode() override { return light_.hud; }
    void set_is_playerlight(bool player_light) override
    {
        light_.player_light = player_light;
    }

    IRender_Light* dcast_Light() override { return this; }
    Fvector spatial_sector_point() override;
    const xray::render::r5::FrameLight& frame_light() const noexcept
    {
        return light_;
    }
    std::uint64_t revision() const noexcept { return revision_; }
    // Lights of the level file. The lightmaps already hold their light.
    void set_level_light() noexcept { level_light_ = true; }
    bool is_level_light() const noexcept { return level_light_; }

private:
    void mark_changed() noexcept { ++revision_; }
    void update_spatial_bounds();

    xray::render::r5::FrameLight light_;
    std::uint64_t revision_ = 1;
    bool active_ = false;
    bool level_light_ = false;
};

class R5Glow final : public IRender_Glow
{
public:
    void set_active(bool active) override { active_ = active; }
    bool get_active() override { return active_; }
    void set_position(const Fvector& position, float eps = EPS_L) override;
    void set_direction(const Fvector& direction) override;
    void set_radius(float radius) override { radius_ = radius; }
    void set_texture(LPCSTR texture) override { texture_ = texture; }
    void set_color(const Fcolor& color) override { color_ = color; }
    void set_color(float red, float green, float blue) override
    {
        color_.set(red, green, blue, 1.f);
    }

private:
    bool active_ = false;
    float radius_ = 0.f;
    Fvector position_ = {};
    Fvector direction_ = {};
    Fcolor color_ = {};
    shared_str texture_;
};
