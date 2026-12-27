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
    float depth_extent = 256.f;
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
} // namespace xray::render::r5
