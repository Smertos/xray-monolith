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
            rejects_invalid_basis_or_settings() ?
        0 :
        1;
}
