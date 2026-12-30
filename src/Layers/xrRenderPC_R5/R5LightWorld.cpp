#include "R5LightWorld.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace xray::render::r5
{
namespace
{
bool finite_light_values(const float* values, std::size_t count) noexcept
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
    return finite_light_values(light.position, 3) &&
        finite_light_values(light.direction, 3) &&
        finite_light_values(light.right, 3) &&
        finite_light_values(light.color, 4) &&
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

std::array<float, 4> r4_light_sphere(const FrameLight& light) noexcept
{
    float offset = 0.f;
    float radius = light.range;
    if (light.type == FrameLightType::Spot)
    {
        const float half_cone = light.cone * .5f;
        if (light.cone >= 1.5707963268f)
        {
            offset = light.range;
            radius = light.range * std::tan(half_cone);
        }
        else
        {
            const float cosine = std::cos(half_cone);
            radius = light.range / (2.f * cosine * cosine);
            offset = radius;
        }
    }
    else if (light.type == FrameLightType::OmniPart)
    {
        radius = light.range * .7071067812f;
        offset = radius;
    }
    return {light.position[0] + light.direction[0] * offset,
        light.position[1] + light.direction[1] * offset,
        light.position[2] + light.direction[2] * offset, radius};
}

bool r4_marks_no_pixel(const FrameLight& light) noexcept
{
    return light.hud && light.type == FrameLightType::Point && !light.shadow;
}

float r4_light_fade(const FrameLight& light, const float camera_position[3],
    float slight_fade, float ssa_start, float ssa_end) noexcept
{
    if (!light.shadow)
        return 1.f;
    const std::array<float, 4> sphere = r4_light_sphere(light);
    float distance_squared = 1e-5f;
    for (std::size_t axis = 0; axis != 3; ++axis)
    {
        const float delta = camera_position[axis] - sphere[axis];
        distance_squared += delta * delta;
    }
    // R4 fades each face of a point light on its own; the faces have this radius.
    const float radius = light.type == FrameLightType::Point ?
        sphere[3] * .7071067812f : sphere[3];
    const float ssa = slight_fade * radius / distance_squared;
    return std::sqrt(std::clamp((ssa - ssa_end) / (ssa_start - ssa_end), 0.f, 1.f));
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
