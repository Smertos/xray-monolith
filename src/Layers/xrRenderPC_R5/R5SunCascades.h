#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace xray::render::r5
{
inline constexpr std::size_t R5SunCascadeCount = 3;

struct R5SunCascadeSettings
{
    std::array<float, R5SunCascadeCount> split_distances{};
    std::array<std::uint32_t, R5SunCascadeCount> resolutions{};
    float transition_fraction = 0.1f;
    // Range of the maps on both sides of the middle of a cascade. R4 looks for
    // casters from 1,200 m toward the sun, so that hills shade the low sun.
    float distance_toward_sun = 1200.f;
    float distance_from_sun = 256.f;
    // The sun shafts look up whole view rays in the last map, so it must begin at
    // the camera. The range in which surfaces use it stays the same.
    bool last_covers_camera = false;
};

struct R5SunCascadeInput
{
    std::array<float, 3> camera_position{};
    std::array<float, 3> camera_forward{};
    std::array<float, 3> camera_right{};
    std::array<float, 3> camera_up{};
    std::array<float, 3> sun_direction{};
    float tangent_half_vertical_fov = 0.f;
    float aspect_ratio = 0.f;
    float near_distance = 0.f;
};

struct R5SunCascade
{
    // Row-major matrix for mul(matrix, float4(world_position, 1)).
    std::array<float, 16> view_projection{};
    float near_distance = 0.f;
    float far_distance = 0.f;
    float inverse_extent = 0.f;
    // Added to the receiver's light-space depth; negative is toward the sun.
    float depth_bias = 0.f;
    // World distance to push a receiver along its normal, before scaling by the
    // sine of the angle between that normal and the sun.
    float normal_offset = 0.f;
    float transition_width = 0.f;
};

struct R5SunCascadeSet
{
    std::array<R5SunCascade, R5SunCascadeCount> cascades{};
    std::uint32_t valid_mask = 0;
};

R5SunCascadeSettings default_r5_sun_cascade_settings();

bool build_r5_sun_cascades(const R5SunCascadeInput& input,
    const R5SunCascadeSettings& settings, R5SunCascadeSet& output);

// The space from which something can shadow what the camera sees. A point p is
// inside if normal * p + distance <= 0 for the four values of every plane.
struct R5SunCasterVolume
{
    std::array<std::array<float, 4>, 12> planes{};
    std::size_t plane_count = 0;
};

// Sweeps the camera frustum, up to the last cascade, toward the sun. It holds the
// casters of all cascades, as cull_frustum of R4 render_sun_cascade does for one.
bool build_r5_sun_caster_volume(const R5SunCascadeInput& input,
    const R5SunCascadeSettings& settings, R5SunCasterVolume& output);
} // namespace xray::render::r5
