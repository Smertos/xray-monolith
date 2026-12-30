#include "R5FrameEnvironment.h"
#include "R5LightWorld.h"

// Release defines NDEBUG, which would remove every check below.
#undef NDEBUG
#include <array>
#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

int R5LightWorldTests(int, char**)
{
    using namespace xray::render::r5;

    FrameLight point;
    point.shadow = true;
    point.volumetric = true;
    point.player_light = true;
    point.position[0] = 4.f;
    point.range = 12.f;
    assert(valid_frame_light(point));
    const float camera_at_origin[3] = {};
    assert(frame_light_influence_distance_squared(point, camera_at_origin) == 0.f);
    FrameLight nearer_volume = point;
    nearer_volume.position[0] = 20.f;
    nearer_volume.range = 15.f;
    FrameLight farther_volume = point;
    farther_volume.position[0] = 12.f;
    farther_volume.range = 2.f;
    assert(frame_light_influence_distance_squared(nearer_volume, camera_at_origin) <
        frame_light_influence_distance_squared(farther_volume, camera_at_origin));

    FrameLight hud;
    hud.type = FrameLightType::Spot;
    hud.hud = true;
    hud.cone = 0.8f;
    hud.texture = "internal/internal_light_att";
    assert(valid_frame_light(hud));

    FrameLight reflected;
    reflected.type = FrameLightType::Reflected;
    reflected.cone = 3.1415926536f;
    assert(valid_frame_light(reflected));
    FrameLight invalid_spot_cone = hud;
    invalid_spot_cone.cone = reflected.cone;
    assert(!valid_frame_light(invalid_spot_cone));

    FrameLightSet lights;
    assert(lights.replace({point, hud}));
    assert(lights.lights().size() == 2);
    assert(lights.shadowed_count() == 1);
    assert(lights.volumetric_count() == 1);
    assert(lights.hud_count() == 1);
    assert(lights.player_light_count() == 1);

    std::vector<FrameLight> reusable;
    reusable.reserve(4);
    reusable.push_back(point);
    const FrameLight* first_storage = reusable.data();
    assert(lights.replace_reusing(reusable));
    assert(lights.lights().data() == first_storage);
    assert(reusable.size() == 2);
    reusable.clear();
    reusable.push_back(hud);
    const FrameLight* second_storage = reusable.data();
    assert(lights.replace_reusing(reusable));
    assert(lights.lights().data() == second_storage);
    assert(reusable.data() == first_storage);

    FrameLight invalid = point;
    invalid.range = -1.f;
    assert(!lights.replace({invalid}));
    assert(lights.lights().size() == 1);

    // light::spatial_move and light::get_LOD.
    FrameLight spot;
    spot.type = FrameLightType::Spot;
    spot.direction[1] = 0.f;
    spot.direction[2] = 1.f;
    spot.range = 10.f;
    spot.cone = 1.0471975512f;
    const std::array<float, 4> sphere = r4_light_sphere(spot);
    assert(std::abs(sphere[2] - 20.f / 3.f) < 1e-3f && std::abs(sphere[3] - 20.f / 3.f) < 1e-3f);
    const float near_camera[3] = {0.f, 0.f, 20.f / 3.f + 1.f};
    const float far_camera[3] = {0.f, 0.f, 20.f / 3.f + 100.f};
    const float between[3] = {0.f, 0.f, 20.f / 3.f + 10.f};
    assert(r4_light_fade(spot, far_camera, .5f, .1f, .01f) == 1.f);
    spot.shadow = true;
    assert(r4_light_fade(spot, near_camera, .5f, .1f, .01f) == 1.f);
    assert(r4_light_fade(spot, far_camera, .5f, .1f, .01f) == 0.f);
    // ssa = .5 * 6.667 / 100 = .0333, a quarter of the way: sqrt(.259).
    assert(std::abs(r4_light_fade(spot, between, .5f, .1f, .01f) - .509f) < 1e-3f);
    // A point light fades like its faces, whose sphere is smaller.
    FrameLight lamp = spot;
    lamp.type = FrameLightType::Point;
    const float beside[3] = {10.f, 0.f, 0.f};
    // ssa = .5 * 7.071 / 100 = .0354: sqrt(.282).
    assert(std::abs(r4_light_fade(lamp, beside, .5f, .1f, .01f) - .531f) < 1e-3f);

    // accum_point of stock R4: what the stencil finds for a light in the hands.
    const auto stored = [](float near_plane, float distance) {
        constexpr float FarPlane = 400.f;
        return .02f * FarPlane / (FarPlane - near_plane) * (1.f - near_plane / distance);
    };
    // The back of the volume must lie behind the pixel.
    const auto marks = [&stored](float pixel_depth, float light_ends) {
        return stored(.2f, light_ends) > pixel_depth;
    };
    // As the game places them, with their ranges: the light around device_flashlight, and
    // the light of detector_simple. The hands that hold them lie around the lamps.
    for (const auto& [lamp_depth, range] : {std::pair{.238f, .5f}, {.461f, .1f}})
    {
        for (const float beside : {-.12f, 0.f, .12f})
            assert(!marks(stored(.005f, lamp_depth + beside), lamp_depth + range));
    }
    // The world lies behind the first 2% of the depth.
    assert(!marks(.021f, 100.f));
    // It would need a light of many metres.
    assert(marks(stored(.005f, .15f), 7.f) && !marks(stored(.005f, .15f), 5.f));
    FrameLight held;
    held.type = FrameLightType::Point;
    held.range = .5f;
    held.shadow = false;
    assert(!r4_marks_no_pixel(held));
    held.hud = true;
    assert(r4_marks_no_pixel(held));
    // The beam of the flashlight, and the six faces of a light with shadows, use accum_spot.
    held.shadow = true;
    assert(!r4_marks_no_pixel(held));
    held.type = FrameLightType::Spot;
    assert(!r4_marks_no_pixel(held));

    FrameEnvironment environment;
    environment.sun_color[0] = 1.f;
    environment.fog_near = 10.f;
    environment.fog_far = 300.f;
    environment.fog_distance = 300.f;
    environment.far_plane = 350.f;
    environment.sky_texture = "sky/sky_13_cube";
    environment.environment_textures[0] =
        "sky/sky_13_cube#small";
    environment.environment_textures[1] =
        "sky/sky_14_cube#small";
    environment.environment_weight = 0.25f;
    assert(valid_frame_environment(environment));

    environment.environment_weight = 1.25f;
    assert(!valid_frame_environment(environment));
    environment.environment_weight = 0.25f;
    environment.fog_far = 5.f;
    assert(!valid_frame_environment(environment));
    environment.fog_far = 300.f;
    environment.wind_velocity = std::numeric_limits<float>::quiet_NaN();
    assert(!valid_frame_environment(environment));
    environment.wind_velocity = 0.f;
    environment.clouds_color[3] = std::numeric_limits<float>::quiet_NaN();
    assert(!valid_frame_environment(environment));
    environment.clouds_color[3] = 0.f;
    environment.rain_density = 1.25f;
    assert(!valid_frame_environment(environment));
    environment.rain_density = 0.5f;
    environment.rain_color[1] = std::numeric_limits<float>::quiet_NaN();
    assert(!valid_frame_environment(environment));
    return 0;
}
