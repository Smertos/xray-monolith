#include "R5SunCascades.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace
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

bool uses_r4_default_ranges()
{
    R5SunCascadeSet cascades;
    const R5SunCascadeInput input = reference_input();
    const R5SunCascadeSettings settings = default_r5_sun_cascade_settings();
    return expect(settings.resolutions ==
                std::array<std::uint32_t, 3>{2048u, 1536u, 1024u},
               "default resolutions must fit two frames inside 64 MiB") &&
        expect(build_r5_sun_cascades(input, settings, cascades),
               "a finite camera and sun must build cascades") &&
        expect(cascades.valid_mask == 0x7u,
            "all three default cascades must be valid") &&
        expect(cascades.cascades[0].near_distance == .1f &&
                cascades.cascades[0].far_distance == 20.f &&
                cascades.cascades[1].near_distance == 20.f &&
                cascades.cascades[1].far_distance == 40.f &&
                cascades.cascades[2].near_distance == 40.f &&
                cascades.cascades[2].far_distance == 160.f,
            "default cascade ranges must retain the R4 20/40/160 contract") &&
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
        const double view_distance =
            (cascade.near_distance + cascade.far_distance) * .5;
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
            "cascade distances must be strictly increasing");
}
} // namespace

int main()
{
    return uses_r4_default_ranges() &&
            remains_stable_below_one_shadow_texel() &&
            moves_after_crossing_a_shadow_texel() &&
            biases_every_slope_without_losing_contact() &&
            rejects_invalid_basis_or_settings() ?
        0 :
        1;
}
