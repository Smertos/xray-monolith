#include "R5SunCascades.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace xray::render::r5
{
namespace
{
using Vec3 = std::array<float, 3>;

bool finite(float value)
{
    return std::isfinite(value);
}

bool finite(const Vec3& value)
{
    return finite(value[0]) && finite(value[1]) && finite(value[2]);
}

Vec3 add(const Vec3& lhs, const Vec3& rhs)
{
    return {lhs[0] + rhs[0], lhs[1] + rhs[1], lhs[2] + rhs[2]};
}

Vec3 scale(const Vec3& value, float factor)
{
    return {value[0] * factor, value[1] * factor, value[2] * factor};
}

float dot(const Vec3& lhs, const Vec3& rhs)
{
    return lhs[0] * rhs[0] + lhs[1] * rhs[1] + lhs[2] * rhs[2];
}

Vec3 cross(const Vec3& lhs, const Vec3& rhs)
{
    return {lhs[1] * rhs[2] - lhs[2] * rhs[1],
        lhs[2] * rhs[0] - lhs[0] * rhs[2],
        lhs[0] * rhs[1] - lhs[1] * rhs[0]};
}

bool normalize(const Vec3& value, Vec3& output)
{
    const float length_squared = dot(value, value);
    if (!finite(length_squared) || length_squared <= 1.e-12f)
        return false;

    output = scale(value, 1.f / std::sqrt(length_squared));
    return finite(output);
}

float snap(float value, float interval)
{
    return std::floor(value / interval + .5f) * interval;
}

bool valid_settings(const R5SunCascadeInput& input,
    const R5SunCascadeSettings& settings)
{
    if (!finite(input.camera_position) || !finite(input.camera_forward) ||
        !finite(input.camera_right) || !finite(input.camera_up) ||
        !finite(input.sun_direction) ||
        !finite(input.tangent_half_vertical_fov) ||
        !finite(input.aspect_ratio) || !finite(input.near_distance) ||
        input.tangent_half_vertical_fov <= 0.f || input.aspect_ratio <= 0.f ||
        input.near_distance <= 0.f || !finite(settings.transition_fraction) ||
        settings.transition_fraction < 0.f ||
        settings.transition_fraction >= 1.f ||
        !finite(settings.distance_toward_sun) || settings.distance_toward_sun <= 0.f ||
        !finite(settings.distance_from_sun) || settings.distance_from_sun <= 0.f)
        return false;

    float previous = input.near_distance;
    for (std::size_t i = 0; i != R5SunCascadeCount; ++i)
    {
        if (!finite(settings.split_distances[i]) ||
            settings.split_distances[i] < previous ||
            !finite(settings.widths[i]) || settings.widths[i] < 0.f ||
            settings.resolutions[i] == 0)
            return false;
        previous = settings.split_distances[i];
    }
    return true;
}
} // namespace

R5SunCascadeSettings default_r5_sun_cascade_settings()
{
    R5SunCascadeSettings settings;
    // R4 has 20, 40 and 160 m. The middle map is wider here, because it has half the
    // texels, and the last one holds the whole view for the sun shafts.
    settings.widths = {20.f, 64.f, 0.f};
    settings.split_distances = {40.f, 40.f, 160.f};
    settings.resolutions = r5_sun_quality(R5SunQuality::Medium, 2048u).resolutions;
    return settings;
}

R5SunQualitySettings r5_sun_quality(R5SunQuality quality, std::uint32_t map_size)
{
    const std::uint32_t quarter = map_size / 4u;
    switch (quality)
    {
    case R5SunQuality::Low: return {{quarter, quarter, quarter}, 1u};
    case R5SunQuality::Medium: return {{quarter * 2u, quarter * 2u, quarter * 2u}, 0u};
    case R5SunQuality::High: return {{quarter * 2u, quarter * 2u, map_size}, 12u};
    case R5SunQuality::Ultra: return {{quarter * 3u, quarter * 3u, map_size}, 20u};
    default: return {{map_size, map_size, map_size}, 32u};
    }
}

std::uint32_t r5_shadow_map_size(std::string_view command_line)
{
    for (const std::uint32_t size : {4096u, 3072u, 2560u, 1536u})
    {
        if (command_line.contains("-smap" + std::to_string(size)))
            return size;
    }
    return 2048u;
}

bool build_r5_sun_cascades(const R5SunCascadeInput& input,
    const R5SunCascadeSettings& settings, R5SunCascadeSet& output)
{
    output = {};
    if (!valid_settings(input, settings))
        return false;

    Vec3 camera_forward;
    Vec3 camera_right;
    Vec3 camera_up;
    Vec3 light_forward;
    if (!normalize(input.camera_forward, camera_forward) ||
        !normalize(input.camera_right, camera_right) ||
        !normalize(input.camera_up, camera_up) ||
        !normalize(input.sun_direction, light_forward))
        return false;

    const Vec3 reference_up = std::abs(light_forward[1]) < .95f ?
        Vec3{0.f, 1.f, 0.f} : Vec3{1.f, 0.f, 0.f};
    Vec3 light_right;
    if (!normalize(cross(reference_up, light_forward), light_right))
        return false;
    const Vec3 light_up = cross(light_forward, light_right);

    const float depth_range = settings.distance_toward_sun + settings.distance_from_sun;
    const float inverse_depth = 1.f / depth_range;
    for (std::size_t cascade_index = 0;
         cascade_index != R5SunCascadeCount; ++cascade_index)
    {
        const float cascade_far = settings.split_distances[cascade_index];
        // Neither moves nor turns of the camera change the extent. Its texels would
        // slide over the ground otherwise.
        float extent = settings.widths[cascade_index] * .5f;
        Vec3 center = input.camera_position;
        if (extent > 0.f)
        {
            // Along each axis of the map, the camera and the four edges of the view end
            // at the same distance from the borders. So the map holds as much of the view
            // as it can. The camera stays inside the part that r5_sun_map_share gives to
            // this map alone.
            for (const Vec3& axis : {light_right, light_up})
            {
                const float ahead = dot(camera_forward, axis);
                const float aside = input.tangent_half_vertical_fov *
                    (std::abs(dot(camera_right, axis)) * input.aspect_ratio +
                        std::abs(dot(camera_up, axis)));
                const float low = std::min(ahead - aside, 0.f);
                const float high = std::max(ahead + aside, 0.f);
                center = add(center, scale(axis, .86f * extent * (low + high) / (high - low)));
            }
        }
        else
        {
            // A sphere around the view, from the camera on.
            const float half_height = cascade_far * input.tangent_half_vertical_fov;
            const float half_width = half_height * input.aspect_ratio;
            extent = std::ceil(16.f * std::sqrt(cascade_far * cascade_far * .25f +
                half_height * half_height + half_width * half_width)) / 16.f;
            center = add(center, scale(camera_forward, cascade_far * .5f));
        }
        if (!finite(extent) || !finite(center))
            return false;

        const float shadow_texel =
            (2.f * extent) / static_cast<float>(settings.resolutions[cascade_index]);
        const float depth_texel = depth_range / 65536.f;
        const float snapped_right = snap(dot(center, light_right), shadow_texel);
        const float snapped_up = snap(dot(center, light_up), shadow_texel);
        const float snapped_forward =
            snap(dot(center, light_forward), depth_texel);

        R5SunCascade& cascade = output.cascades[cascade_index];
        cascade.far_distance = cascade_far;
        cascade.inverse_extent = 1.f / (2.f * extent);
        // The 3x3 filter compares a receiver with texel centers up to 1.5
        // texels away on each axis. Across that distance r, a plane tilted by
        // theta from the sun changes depth by r * tan(theta). Moving the
        // receiver d along its normal gains d / cos(theta) of clearance, so
        // d = r * sin(theta) covers every slope without tan's blow-up.
        cascade.normal_offset = 1.5f * std::sqrt(2.f) * shadow_texel;
        // Half a texel more absorbs shading normals that differ from the
        // geometry, such as detail normals and vegetation.
        cascade.depth_bias = -.5f * shadow_texel * inverse_depth;
        cascade.transition_width = cascade_far * settings.transition_fraction;

        const float inverse_extent = 1.f / extent;
        cascade.view_projection = {
            light_right[0] * inverse_extent,
            light_right[1] * inverse_extent,
            light_right[2] * inverse_extent,
            -snapped_right * inverse_extent,
            light_up[0] * inverse_extent,
            light_up[1] * inverse_extent,
            light_up[2] * inverse_extent,
            -snapped_up * inverse_extent,
            light_forward[0] * inverse_depth,
            light_forward[1] * inverse_depth,
            light_forward[2] * inverse_depth,
            (settings.distance_toward_sun - snapped_forward) * inverse_depth,
            0.f, 0.f, 0.f, 1.f};

        output.valid_mask |= 1u << cascade_index;
    }
    return true;
}

bool build_r5_sun_caster_volume(const R5SunCascadeInput& input,
    const R5SunCascadeSettings& settings, R5SunCasterVolume& output)
{
    output = {};
    R5SunCascadeSet cascades;
    Vec3 forward;
    Vec3 right;
    Vec3 up;
    Vec3 light;
    if (!build_r5_sun_cascades(input, settings, cascades) ||
        !normalize(input.camera_forward, forward) || !normalize(input.camera_right, right) ||
        !normalize(input.camera_up, up) || !normalize(input.sun_direction, light))
    {
        return false;
    }
    const Vec3 toward_sun = scale(light, -1.f);
    const float far_distance = settings.split_distances.back();
    const float half_height = input.tangent_half_vertical_fov;
    const float half_width = half_height * input.aspect_ratio;

    // Bit 0 selects right, bit 1 up, and bit 2 the far end.
    std::array<Vec3, 8> corners;
    Vec3 center = {};
    for (std::size_t index = 0; index != corners.size(); ++index)
    {
        const float distance = index & 4 ? far_distance : input.near_distance;
        corners[index] = add(add(add(input.camera_position, scale(forward, distance)),
                                 scale(right, (index & 1 ? half_width : -half_width) * distance)),
            scale(up, (index & 2 ? half_height : -half_height) * distance));
        center = add(center, scale(corners[index], 1.f / static_cast<float>(corners.size())));
    }
    // A receiver samples the last map up to this far beside itself.
    const float margin = 2.f * cascades.cascades.back().normal_offset;
    const auto add_plane = [&](const Vec3& normal, const Vec3& point) {
        Vec3 unit;
        // An edge along the light has no plane. Without it the volume only grows.
        if (!normalize(normal, unit))
            return;
        if (dot(unit, center) > dot(unit, point))
            unit = scale(unit, -1.f);
        output.planes[output.plane_count++] = {
            unit[0], unit[1], unit[2], -dot(unit, point) - margin};
    };

    // A face that looks toward the sun opens. Where it met a closed one, a plane
    // along the light takes over.
    struct Face
    {
        std::size_t axis;
        std::size_t side;
        bool open;
    };
    std::array<Face, 6> faces;
    for (std::size_t index = 0; index != faces.size(); ++index)
    {
        Face& face = faces[index];
        face.axis = index / 2;
        face.side = index % 2;
        const std::size_t origin = face.side << face.axis;
        const std::size_t first = 1U << ((face.axis + 1) % 3);
        const std::size_t second = 1U << ((face.axis + 2) % 3);
        Vec3 normal = cross(add(corners[origin | first], scale(corners[origin], -1.f)),
            add(corners[origin | second], scale(corners[origin], -1.f)));
        if (dot(normal, center) > dot(normal, corners[origin]))
            normal = scale(normal, -1.f);
        if (!normalize(normal, normal))
            return false;
        face.open = dot(normal, toward_sun) > 0.f;
        if (!face.open)
            add_plane(normal, corners[origin]);
    }
    for (std::size_t left = 0; left != faces.size(); ++left)
    {
        for (std::size_t other = left + 1; other != faces.size(); ++other)
        {
            if (faces[left].axis == faces[other].axis || faces[left].open == faces[other].open)
                continue;
            const std::size_t first = faces[left].side << faces[left].axis |
                faces[other].side << faces[other].axis;
            const std::size_t second =
                first | 1U << (3 - faces[left].axis - faces[other].axis);
            add_plane(cross(add(corners[second], scale(corners[first], -1.f)), toward_sun),
                corners[first]);
        }
    }

    // The maps end here.
    float highest = dot(input.camera_position, toward_sun);
    for (const Vec3& corner : corners)
        highest = std::max(highest, dot(corner, toward_sun));
    output.planes[output.plane_count++] = {toward_sun[0], toward_sun[1], toward_sun[2],
        -highest - settings.distance_toward_sun};
    return true;
}

bool r5_sun_reaches_view(const R5SunCascadeInput& view, std::uint32_t frame,
    const R5FreeDistance& free_distance)
{
    constexpr float Sight = 200.f;
    constexpr float TowardSun = 1200.f;
    Vec3 toward_sun;
    if (!normalize(scale(view.sun_direction, -1.f), toward_sun))
        return false;
    for (std::uint32_t line = 0; line != 4; ++line)
    {
        // Spreads the lines evenly over the picture and the time.
        const double index = frame * 4. + line;
        const auto part = [index](double step) {
            return static_cast<float>(index * step - std::floor(index * step)); };
        const float up = (part(.5698402910) * 2.f - 1.f) * view.tangent_half_vertical_fov;
        const float right = (part(.7548776662) * 2.f - 1.f) * view.tangent_half_vertical_fov *
            view.aspect_ratio;
        Vec3 sight;
        if (!normalize(add(view.camera_forward, add(scale(view.camera_right, right),
                           scale(view.camera_up, up))), sight))
        {
            return false;
        }
        const float distance = free_distance(view.camera_position, sight, Sight);
        if (distance >= Sight)
            return true;
        for (const float along : {std::max(distance - .05f, 0.f), distance * part(.6180339887)})
        {
            const Vec3 place = add(view.camera_position, scale(sight, along));
            if (free_distance(place, toward_sun, TowardSun) >= TowardSun)
                return true;
        }
    }
    return false;
}
} // namespace xray::render::r5
