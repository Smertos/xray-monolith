#include "R5LightWorld.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace xray::render::r5
{
namespace
{
bool finite_values(const float* values, std::size_t count) noexcept
{
    return std::all_of(values, values + count,
        [](float value) { return std::isfinite(value); });
}
}

bool valid_frame_light(const FrameLight& light) noexcept
{
    const bool cone_valid =
        std::isfinite(light.cone) && light.cone >= 0.f &&
        ((light.type == FrameLightType::Reflected &&
             light.cone <= 3.1415926536f) ||
            (light.type != FrameLightType::Reflected &&
                light.cone < 2.1118483949f));
    return finite_values(light.position, 3) &&
        finite_values(light.direction, 3) &&
        finite_values(light.right, 3) &&
        finite_values(light.color, 4) &&
        std::isfinite(light.range) && light.range >= 0.f &&
        cone_valid &&
        std::isfinite(light.virtual_size) && light.virtual_size >= 0.f &&
        std::isfinite(light.volumetric_quality) &&
        light.volumetric_quality >= 0.f &&
        std::isfinite(light.volumetric_intensity) &&
        light.volumetric_intensity >= 0.f &&
        std::isfinite(light.volumetric_distance) &&
        light.volumetric_distance >= 0.f;
}

float frame_light_influence_distance_squared(
    const FrameLight& light, const float camera_position[3]) noexcept
{
    const float dx = light.position[0] - camera_position[0];
    const float dy = light.position[1] - camera_position[1];
    const float dz = light.position[2] - camera_position[2];
    const float center_distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float outside_distance = std::max(center_distance - light.range, 0.f);
    return outside_distance * outside_distance;
}

bool FrameLightSet::replace(std::vector<FrameLight> lights) noexcept
{
    return replace_reusing(lights);
}

bool FrameLightSet::replace_reusing(std::vector<FrameLight>& lights) noexcept
{
    if (!std::all_of(lights.begin(), lights.end(), valid_frame_light))
        return false;
    std::size_t shadowed = 0;
    std::size_t volumetric = 0;
    std::size_t hud = 0;
    std::size_t player = 0;
    for (const FrameLight& light : lights)
    {
        shadowed += light.shadow ? 1u : 0u;
        volumetric += light.volumetric ? 1u : 0u;
        hud += light.hud ? 1u : 0u;
        player += light.player_light ? 1u : 0u;
    }
    lights_.swap(lights);
    shadowed_count_ = shadowed;
    volumetric_count_ = volumetric;
    hud_count_ = hud;
    player_light_count_ = player;
    return true;
}

void FrameLightSet::clear() noexcept
{
    lights_.clear();
    shadowed_count_ = 0;
    volumetric_count_ = 0;
    hud_count_ = 0;
    player_light_count_ = 0;
}
} // namespace xray::render::r5
