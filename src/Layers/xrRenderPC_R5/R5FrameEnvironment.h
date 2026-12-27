#pragma once

#include <string>

namespace xray::render::r5
{
struct FrameEnvironment
{
    float sun_direction[3] = {0.f, -1.f, 0.f};
    float sun_color[3] = {};
    float ambient[3] = {};
    float hemi_color[4] = {};
    float fog_color[3] = {};
    float sky_color[3] = {};
    float clouds_color[4] = {};
    float rain_color[3] = {};
    float rain_density = 0.f;
    float water_intensity = 1.f;
    float sun_shafts_intensity = 0.f;
    float fog_density = 0.f;
    float fog_near = 0.f;
    float fog_far = 0.f;
    float fog_distance = 0.f;
    float far_plane = 1000.f;
    float sky_rotation = 0.f;
    float wind_velocity = 0.f;
    float wind_direction = 0.f;
    float volumetric_intensity_factor = 1.f;
    float volumetric_distance_factor = 1.f;
    std::string sky_texture;
    std::string sky_textures[2];
    std::string cloud_textures[2];
    std::string environment_textures[2];
    float environment_weight = 0.f;
};

bool valid_frame_environment(const FrameEnvironment& environment) noexcept;
} // namespace xray::render::r5
