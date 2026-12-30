#include "R5SunCascades.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <utility>

namespace r5_sun_cascades_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

R5SunCascadeInput reference_input()
{
    R5SunCascadeInput input;
    input.camera_position = {0.f, 2.f, 0.f};
    input.camera_forward = {0.f, 0.f, 1.f};
    input.camera_right = {1.f, 0.f, 0.f};
    input.camera_up = {0.f, 1.f, 0.f};
    input.sun_direction = {.35f, -.9f, .2f};
    input.tangent_half_vertical_fov = .577350269f;
    input.aspect_ratio = 16.f / 9.f;
    input.near_distance = .1f;
    return input;
}

bool quality_sets_the_map_sizes()
{
    using Sizes = std::array<std::uint32_t, 3>;
    const auto pixels = [](R5SunQuality quality) {
        std::uint64_t sum = 0;
        for (const std::uint32_t size : r5_sun_quality(quality, 2048).resolutions)
            sum += std::uint64_t{size} * size;
        return sum;
    };
    return expect(r5_sun_quality(R5SunQuality::Low, 2048).resolutions == Sizes{512, 512, 512} &&
                r5_sun_quality(R5SunQuality::Medium, 1536).resolutions == Sizes{768, 768, 768} &&
                r5_sun_quality(R5SunQuality::High, 2048).resolutions == Sizes{1024, 1024, 2048} &&
                r5_sun_quality(R5SunQuality::Ultra, 2048).resolutions == Sizes{1536, 1536, 2048} &&
                r5_sun_quality(R5SunQuality::Extreme, 4096).resolutions == Sizes{4096, 4096, 4096},
               "each quality must have its map sizes") &&
        expect(pixels(R5SunQuality::Low) * 4 == pixels(R5SunQuality::Medium),
            "the lowest quality must draw a quarter of the pixels") &&
        expect(r5_shadow_map_size("-dbg -smap4096 -nointro") == 4096 &&
                r5_shadow_map_size("-smap1536") == 1536 &&
                r5_shadow_map_size("-smap2048") == 2048 && r5_shadow_map_size("") == 2048,
            "the launcher must set the size of the maps");
}

bool sets_the_widths_of_the_maps()
{
    R5SunCascadeSet cascades;
    const R5SunCascadeInput input = reference_input();
    const R5SunCascadeSettings settings = default_r5_sun_cascade_settings();
    return expect(settings.resolutions ==
                std::array<std::uint32_t, 3>{1024u, 1024u, 1024u},
               "the default quality must use half the size of the maps of R4") &&
        expect(build_r5_sun_cascades(input, settings, cascades),
               "a finite camera and sun must build cascades") &&
        expect(cascades.valid_mask == 0x7u,
            "all three default cascades must be valid") &&
        expect(cascades.cascades[0].inverse_extent == 1.f / 20.f &&
                cascades.cascades[1].inverse_extent == 1.f / 64.f &&
                cascades.cascades[0].far_distance == 40.f &&
                cascades.cascades[1].far_distance == 40.f &&
                cascades.cascades[2].far_distance == 160.f,
            "the near map must be as wide as in R4, and the sun must end where it does") &&
        expect(std::ranges::all_of(cascades.cascades,
                   [](const R5SunCascade& cascade) {
                       return cascade.inverse_extent > 0.f &&
                           cascade.depth_bias < 0.f &&
                           cascade.normal_offset > 0.f &&
                           std::ranges::all_of(cascade.view_projection,
                               [](float value) { return std::isfinite(value); });
                   }),
            "cascade matrices and sampling parameters must be finite");
}

bool remains_stable_below_one_shadow_texel()
{
    const R5SunCascadeInput original = reference_input();
    R5SunCascadeInput moved = original;
    moved.camera_position[0] += .001f;
    R5SunCascadeSet first;
    R5SunCascadeSet second;
    return expect(build_r5_sun_cascades(original,
                      default_r5_sun_cascade_settings(), first) &&
                build_r5_sun_cascades(moved,
                    default_r5_sun_cascade_settings(), second),
               "both stable-cascade inputs must build") &&
        expect(first.cascades[0].view_projection ==
                second.cascades[0].view_projection,
            "sub-texel camera motion must not move the near shadow projection");
}

bool moves_after_crossing_a_shadow_texel()
{
    const R5SunCascadeInput original = reference_input();
    R5SunCascadeInput moved = original;
    moved.camera_position[0] += 1.f;
    R5SunCascadeSet first;
    R5SunCascadeSet second;
    return expect(build_r5_sun_cascades(original,
                      default_r5_sun_cascade_settings(), first) &&
                build_r5_sun_cascades(moved,
                    default_r5_sun_cascade_settings(), second),
               "both crossed-texel inputs must build") &&
        expect(first.cascades[0].view_projection !=
                second.cascades[0].view_projection,
            "camera movement past one texel must advance the near projection");
}

// The first two maps, for any view: their texels lie at the same places of the world, so
// edges of shadows do not swim while the camera walks, turns or zooms. The camera and
// what is right before it are inside.
bool fixed_maps_keep_their_texels()
{
    std::uint32_t state = 7;
    const auto random = [&state](float low, float high) {
        state = state * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<float>(state >> 8) / 16777216.f;
    };
    const R5SunCascadeSettings settings = default_r5_sun_cascade_settings();
    for (int sun = 0; sun != 40; ++sun)
    {
        R5SunCascadeInput input = reference_input();
        const float azimuth = random(-3.1f, 3.1f), height = random(.02f, 1.55f);
        input.sun_direction = {std::cos(height) * std::sin(azimuth), -std::sin(height),
            std::cos(height) * std::cos(azimuth)};
        R5SunCascadeSet first;
        for (int view = 0; view != 100; ++view)
        {
            const float yaw = random(-3.1f, 3.1f), pitch = random(-1.5f, 1.5f);
            input.camera_position = {random(-900, 900), random(-40, 40), random(-900, 900)};
            input.camera_forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                std::cos(yaw) * std::cos(pitch)};
            input.camera_right = {std::cos(yaw), 0.f, -std::sin(yaw)};
            input.camera_up = {-std::sin(yaw) * std::sin(pitch), std::cos(pitch),
                -std::cos(yaw) * std::sin(pitch)};
            input.tangent_half_vertical_fov = random(.02f, .8f);
            R5SunCascadeSet maps;
            if (!expect(build_r5_sun_cascades(input, settings, maps), "every view must have maps"))
                return false;
            if (view == 0)
                first = maps;
            for (std::size_t map = 0; map != 2; ++map)
            {
                const auto& matrix = maps.cascades[map].view_projection;
                const auto& usual = first.cascades[map].view_projection;
                const auto place = [&](float distance, std::size_t row) {
                    float value = matrix[row * 4 + 3];
                    for (std::size_t axis = 0; axis != 3; ++axis)
                    {
                        value += matrix[row * 4 + axis] * (input.camera_position[axis] +
                            input.camera_forward[axis] * distance);
                    }
                    return value;
                };
                for (std::size_t row = 0; row != 2; ++row)
                {
                    const double texels = (static_cast<double>(matrix[row * 4 + 3]) -
                        usual[row * 4 + 3]) * settings.resolutions[map] / 2.;
                    if (!expect(std::equal(matrix.begin() + row * 4, matrix.begin() + row * 4 + 3,
                                    usual.begin() + row * 4),
                            "a map must not turn or change its scale with the camera") ||
                        !expect(std::abs(texels - std::round(texels)) < .05,
                            "a map must move by whole texels") ||
                        // R5_SUN_MAP_END less R5_SUN_MAP_BLEND in sun_maps.hlsl.
                        !expect(std::abs(place(0.f, row)) < .88f,
                            "the near part of a map must hold the camera") ||
                        !expect(std::abs(place(settings.widths[map] * .25f, row)) < .98f,
                            "a map must hold what is right before the camera"))
                    {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

using Vec3d = std::array<double, 3>;

double dot(const Vec3d& left, const Vec3d& right)
{
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

// Runs r5_sample_sun_shadow_map from deferred_light.hlsl for one receiver.
// The map holds a plane through surface_point, which is the receiver itself for
// a self-shadowing test and a separate occluder otherwise. Returns lit taps.
int lit_taps(const R5SunCascade& cascade, std::uint32_t resolution,
    const Vec3d& sun, const Vec3d& receiver, const Vec3d& surface_point,
    const Vec3d& normal)
{
    const auto row = [&](std::size_t index) {
        return Vec3d{cascade.view_projection[index * 4],
            cascade.view_projection[index * 4 + 1],
            cascade.view_projection[index * 4 + 2]};
    };
    const auto project = [&](const Vec3d& position) {
        Vec3d clip;
        for (std::size_t index = 0; index != 3; ++index)
            clip[index] = dot(row(index), position) +
                cascade.view_projection[index * 4 + 3];
        return clip;
    };
    // Plane depth as a function of clip xy: normal in clip space.
    Vec3d clip_normal;
    for (std::size_t index = 0; index != 3; ++index)
    {
        const Vec3d axis = row(index);
        clip_normal[index] = dot(axis, normal) / dot(axis, axis);
    }
    const Vec3d plane = project(surface_point);

    const double sun_cosine = -dot(normal, sun);
    const double offset = cascade.normal_offset *
        std::sqrt(std::max(0., 1. - sun_cosine * sun_cosine));
    Vec3d shifted = receiver;
    for (std::size_t axis = 0; axis != 3; ++axis)
        shifted[axis] += normal[axis] * offset;
    const Vec3d coordinate = project(shifted);
    const int center_x = static_cast<int>((coordinate[0] * .5 + .5) * resolution);
    const int center_y = static_cast<int>((coordinate[1] * .5 + .5) * resolution);
    int lit = 0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            const double tap_x = (center_x + x + .5) / resolution * 2. - 1.;
            const double tap_y = (center_y + y + .5) / resolution * 2. - 1.;
            const double blocker = plane[2] -
                (clip_normal[0] * (tap_x - plane[0]) +
                    clip_normal[1] * (tap_y - plane[1])) / clip_normal[2];
            lit += coordinate[2] + cascade.depth_bias <= blocker ? 1 : 0;
        }
    }
    return lit;
}

bool biases_every_slope_without_losing_contact()
{
    const R5SunCascadeInput input = reference_input();
    const R5SunCascadeSettings settings = default_r5_sun_cascade_settings();
    R5SunCascadeSet cascades;
    if (!expect(build_r5_sun_cascades(input, settings, cascades),
            "reference cascades must build"))
    {
        return false;
    }
    Vec3d sun = {input.sun_direction[0], input.sun_direction[1], input.sun_direction[2]};
    const double length = std::sqrt(dot(sun, sun));
    for (double& component : sun)
        component /= length;
    const double planar = std::sqrt(sun[0] * sun[0] + sun[2] * sun[2]);
    const Vec3d side = {-sun[2] / planar, 0., sun[0] / planar};
    const Vec3d up = {sun[1] * side[2], sun[2] * side[0] - sun[0] * side[2],
        -sun[1] * side[0]};

    bool acne_free = true;
    bool keeps_contact = true;
    for (std::size_t index = 0; index != R5SunCascadeCount; ++index)
    {
        const R5SunCascade& cascade = cascades.cascades[index];
        const double texel =
            1. / (cascade.inverse_extent * settings.resolutions[index]);
        const double view_distance = .25 / cascade.inverse_extent;
        for (double degrees : {0., 20., 45., 60., 75., 85.})
        {
            const double slope = degrees * 3.14159265358979323846 / 180.;
            for (int sample = 0; sample != 256; ++sample)
            {
                const double azimuth = sample * 2.399963;
                Vec3d normal;
                Vec3d receiver;
                for (std::size_t axis = 0; axis != 3; ++axis)
                {
                    normal[axis] = -sun[axis] * std::cos(slope) +
                        (side[axis] * std::cos(azimuth) +
                            up[axis] * std::sin(azimuth)) * std::sin(slope);
                    receiver[axis] = input.camera_position[axis] +
                        input.camera_forward[axis] * view_distance +
                        side[axis] * sample * .37 * texel +
                        up[axis] * sample * .61 * texel;
                }
                acne_free = acne_free &&
                    lit_taps(cascade, settings.resolutions[index], sun, receiver,
                        receiver, normal) == 9;

                // An occluder facing the sun, four texels above flat ground.
                Vec3d occluder = receiver;
                Vec3d facing;
                for (std::size_t axis = 0; axis != 3; ++axis)
                {
                    occluder[axis] -= sun[axis] * 4. * texel;
                    facing[axis] = -sun[axis];
                }
                keeps_contact = keeps_contact &&
                    lit_taps(cascade, settings.resolutions[index], sun, receiver,
                        occluder, facing) == 0;
            }
        }
    }
    return expect(acne_free, "no planar receiver may shadow itself at any slope") &&
        expect(keeps_contact, "a nearby occluder must still cast a full shadow");
}

// The sun shafts look up every point between the camera and a surface in the last map. It
// also serves surfaces that the other maps do not hold.
bool last_map_covers_whole_view_rays()
{
    // Up to 70 degrees. Far corners of a wider view leave the depth of the map.
    for (const float half_height : {.02f, .09f, .13f, .18f, .25f, .5f, .7f})
    {
        for (int side = 0; side != 12; ++side)
        {
            R5SunCascadeInput input = reference_input();
            input.camera_position = {130.f, -7.f, 45.f};
            input.tangent_half_vertical_fov = half_height;
            const float angle = .5236f * static_cast<float>(side);
            input.sun_direction = {std::cos(angle), -.3f, std::sin(angle)};
            const auto inside = [&](const R5SunCascade& cascade, float x, float y, float z) {
                const std::array<float, 3> point = {
                    input.camera_position[0] + x, input.camera_position[1] + y,
                    input.camera_position[2] + z};
                for (std::size_t row = 0; row != 3; ++row)
                {
                    const float* values = cascade.view_projection.data() + row * 4;
                    const float value = values[0] * point[0] + values[1] * point[1] +
                        values[2] * point[2] + values[3];
                    // The map snaps to whole texels.
                    constexpr float Texel = 2.f / 1024.f;
                    if (value > 1.f + Texel || value < (row == 2 ? 0.f : -1.f - Texel))
                        return false;
                }
                return true;
            };
            R5SunCascadeSet maps;
            if (!expect(build_r5_sun_cascades(input, default_r5_sun_cascade_settings(), maps),
                    "every view must have maps"))
            {
                return false;
            }
            for (const float distance : {0.f, .5f, 5.f, 17.f, 40.f, 100.f, 160.f})
            {
                for (const float across : {-1.f, 0.f, 1.f})
                {
                    const float height = across * half_height * distance;
                    const float width = height * input.aspect_ratio;
                    if (!expect(inside(maps.cascades[2], width, height, distance) &&
                                inside(maps.cascades[2], -width, height, distance),
                            "the last map must hold whole view rays"))
                    {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

// Compares the caster volume with its definition: a point belongs to it if its
// shadow falls on something in the camera frustum.
bool holds_exactly_the_casters_of_visible_receivers()
{
    using Vector = std::array<float, 3>;
    const auto along = [](const Vector& origin, const Vector& direction, float distance) {
        return Vector{origin[0] + direction[0] * distance, origin[1] + direction[1] * distance,
            origin[2] + direction[2] * distance};
    };
    const auto dot = [](const Vector& left, const Vector& right) {
        return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
    };
    const R5SunCascadeSettings settings = default_r5_sun_cascade_settings();
    std::uint32_t state = 1;
    const auto random = [&state](float low, float high) {
        state = state * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<float>(state >> 8) / 16777216.f;
    };
    std::size_t casters = 0;
    std::size_t others = 0;
    for (int view = 0; view != 40; ++view)
    {
        const float yaw = random(-3.1f, 3.1f), pitch = random(-1.4f, 1.4f);
        R5SunCascadeInput input = reference_input();
        input.camera_position = {random(-300, 300), random(-20, 20), random(-300, 300)};
        input.camera_forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch),
            std::cos(yaw) * std::cos(pitch)};
        input.camera_right = {std::cos(yaw), 0.f, -std::sin(yaw)};
        input.camera_up = {-std::sin(yaw) * std::sin(pitch), std::cos(pitch),
            -std::cos(yaw) * std::sin(pitch)};
        const float azimuth = random(-3.1f, 3.1f), height = random(.1f, 1.5f);
        const Vector light = {std::cos(height) * std::sin(azimuth), -std::sin(height),
            std::cos(height) * std::cos(azimuth)};
        input.sun_direction = light;
        R5SunCasterVolume volume;
        if (!expect(build_r5_sun_caster_volume(input, settings, volume),
                "a finite camera and sun must have a caster volume"))
        {
            return false;
        }
        const auto inside = [&](const Vector& point) {
            return std::all_of(volume.planes.begin(), volume.planes.begin() + volume.plane_count,
                [&](const std::array<float, 4>& plane) {
                    return dot({plane[0], plane[1], plane[2]}, point) + plane[3] <= 0.f;
                });
        };
        const auto visible = [&](const Vector& point, float margin) {
            const Vector offset = {point[0] - input.camera_position[0],
                point[1] - input.camera_position[1], point[2] - input.camera_position[2]};
            const float distance = dot(offset, input.camera_forward);
            const float half_height = distance * input.tangent_half_vertical_fov;
            return distance >= -margin && distance <= 160.f + margin &&
                std::abs(dot(offset, input.camera_up)) <= half_height + margin &&
                std::abs(dot(offset, input.camera_right)) <=
                    half_height * input.aspect_ratio + margin;
        };
        for (int sample = 0; sample != 50; ++sample)
        {
            const float distance = random(.2f, 159.f);
            const float half_height = distance * input.tangent_half_vertical_fov;
            const Vector receiver = along(along(along(input.camera_position,
                                                    input.camera_forward, distance),
                                              input.camera_up,
                                              random(-half_height, half_height)),
                input.camera_right, random(-half_height, half_height) * input.aspect_ratio);
            if (!expect(inside(along(receiver, light, -random(0.f, 1190.f))),
                    "what shadows a visible point must be in the caster volume"))
            {
                return false;
            }
        }
        for (int sample = 0; sample != 200; ++sample)
        {
            const Vector point = along(input.camera_position,
                {random(-1, 1), random(-1, 1), random(-1, 1)}, 300.f);
            bool shadows = false;
            for (float distance = 0.f; !shadows && distance < 1700.f; distance += .5f)
                shadows = visible(along(point, light, distance), 12.f);
            casters += inside(point);
            others += !shadows;
            if (!expect(shadows || !inside(point),
                    "the caster volume must not hold what shadows nothing visible"))
            {
                return false;
            }
        }
    }
    return expect(casters > 200 && others > 200, "the samples must cover both sides");
}

// A hill far toward a low sun must land inside the map of what it shades.
bool holds_the_depth_of_distant_casters()
{
    R5SunCascadeInput input = reference_input();
    input.sun_direction = {.9962f, -.0872f, 0.f};
    R5SunCascadeSet cascades;
    if (!expect(build_r5_sun_cascades(input, default_r5_sun_cascade_settings(), cascades),
            "a low sun must have cascades"))
    {
        return false;
    }
    for (const R5SunCascade& cascade : cascades.cascades)
    {
        for (const float receiver : {0.f, cascade.far_distance})
        {
            for (const float toward_sun : {0.f, 1000.f})
            {
                float depth = cascade.view_projection[11];
                for (std::size_t axis = 0; axis != 3; ++axis)
                {
                    depth += cascade.view_projection[8 + axis] *
                        (input.camera_position[axis] + input.camera_forward[axis] * receiver -
                            input.sun_direction[axis] * toward_sun);
                }
                if (!expect(depth > 0.f && depth < 1.f,
                        "a caster 1,000 m away must be in the shadow map"))
                {
                    return false;
                }
            }
        }
    }
    return true;
}

bool rejects_invalid_basis_or_settings()
{
    R5SunCascadeInput input = reference_input();
    input.sun_direction = {0.f, 0.f, 0.f};
    R5SunCascadeSet cascades;
    R5SunCascadeSettings settings = default_r5_sun_cascade_settings();
    const bool rejects_direction = !build_r5_sun_cascades(input, settings, cascades);
    input = reference_input();
    settings.split_distances = {20.f, 10.f, 160.f};
    return expect(rejects_direction,
               "a zero sun direction must be rejected") &&
        expect(!build_r5_sun_cascades(input, settings, cascades),
            "cascade distances must not decrease");
}

// A corridor of 65 m. The camera looks at its closed end, and the other one can be open.
bool finds_the_sun_through_a_far_opening()
{
    const auto frames_until_found = [](bool open, std::array<float, 3> toward_sun, float forward) {
        const R5FreeDistance free_distance = [&](const std::array<float, 3>& from,
                                                 const std::array<float, 3>& direction, float range) {
            constexpr std::array<float, 3> low = {-2.f, -2.f, -5.f};
            constexpr std::array<float, 3> high = {2.f, 2.f, 60.f};
            float distance = range;
            bool through_the_opening = false;
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                if (direction[axis] == 0.f)
                    continue;
                const float end = direction[axis] > 0.f ? high[axis] : low[axis];
                const float reached = std::max((end - from[axis]) / direction[axis], 0.f);
                if (reached < distance)
                {
                    distance = reached;
                    through_the_opening = axis == 2 && direction[axis] > 0.f;
                }
            }
            return through_the_opening && open ? range : distance;
        };
        R5SunCascadeInput view = reference_input();
        view.camera_position = {};
        view.camera_forward = {0.f, 0.f, forward};
        view.camera_right = {forward, 0.f, 0.f};
        view.camera_up = {0.f, 1.f, 0.f};
        view.sun_direction = {-toward_sun[0], -toward_sun[1], -toward_sun[2]};
        for (int frame = 0; frame != 1000; ++frame)
        {
            if (r5_sun_reaches_view(view, static_cast<std::uint32_t>(frame), free_distance))
                return frame;
        }
        return -1;
    };
    return expect(frames_until_found(true, {0.f, .01f, 1.f}, -1.f) == 0,
               "a wall in the light of a low sun must be found at once") &&
        expect(frames_until_found(false, {0.f, .01f, 1.f}, -1.f) == -1 &&
                frames_until_found(true, {0.f, 1.f, .1f}, -1.f) == -1,
            "a room that the sun does not reach must stay dark") &&
        expect(frames_until_found(true, {0.f, 1.f, .1f}, 1.f) >= 0,
            "a view through the opening must count as open");
}

// The answers of the GPU are two frames old: two that are not known, then those of the frames.
bool casters_of_the_sun_come_back()
{
    R5UnseenSun sun;
    float now = 100.f;
    std::array<bool, 2> answers = {true, true};
    // Returns how many of the frames had no casters. A night asks nothing, as at the engine.
    const auto frames = [&](int count, bool shines, bool pixel_wants) {
        int missing = 0;
        for (int frame = 0; frame != count; ++frame, now += .02f)
        {
            const bool answer = std::exchange(answers[0], std::exchange(answers[1], !shines || pixel_wants));
            missing += shines && sun.casters_missing(now, false, false, answer);
        }
        return missing;
    };
    if (!expect(frames(200, true, false) > 90 && frames(1, true, false) == 1, "a cellar keeps its casters") ||
        !expect(frames(10, true, true) == 2, "the casters come back later than after two frames") ||
        !expect(frames(90, true, false) == 0, "the casters go before two seconds are over"))
        return false;
    frames(200, true, false);
    if (!expect(!sun.casters_missing(now, true, false, false) && !sun.casters_missing(now, false, true, false),
            "a view into the sun or the open has no casters"))
        return false;
    frames(500, false, false);
    if (!expect(frames(10, true, true) == 0, "the first frames of a day have no sun"))
        return false;
    // The answers of the old level arrive after a long load, and the clock can start again.
    frames(200, true, false);
    sun.forget();
    now = 3.f;
    return expect(frames(10, true, true) == 0, "the first frames of a level have no sun");
}
} // namespace r5_sun_cascades_tests

int R5SunCascadesTests(int, char**)
{
    using namespace r5_sun_cascades_tests;

    return quality_sets_the_map_sizes() && sets_the_widths_of_the_maps() &&
            fixed_maps_keep_their_texels() &&
            remains_stable_below_one_shadow_texel() &&
            moves_after_crossing_a_shadow_texel() &&
            biases_every_slope_without_losing_contact() &&
            last_map_covers_whole_view_rays() &&
            holds_exactly_the_casters_of_visible_receivers() &&
            holds_the_depth_of_distant_casters() &&
            finds_the_sun_through_a_far_opening() &&
            casters_of_the_sun_come_back() &&
            rejects_invalid_basis_or_settings() ?
        0 :
        1;
}
