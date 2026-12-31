#include "R5OrderedDraws.h"
#include "R5StaticVisits.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

namespace r5_gameplay_scene_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

std::array<float, 16> transform(float x, float y, float z)
{
    return {1, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 1, 0, x, y, z, 1};
}

bool builds_dense_gpu_records_without_backend_handles()
{
    const R5GameplayDrawInput inputs[] = {
        {.geometry_index = 7,
            .material_index = 3,
            .world = transform(10, 20, 30),
            .previous_world = transform(9, 19, 29),
            .bounding_sphere = {10, 20, 30, 4},
            .first_index = 12,
            .index_count = 36,
            .vertex_offset = -4,
            .family = R5GameplayShaderFamily::RigidAlphaTest,
            .flags = 1},
        {.geometry_index = 8,
            .material_index = 4,
            .world = transform(1, 2, 3),
            .previous_world = transform(1, 2, 3),
            .index_count = 6,
            .family = R5GameplayShaderFamily::SkinnedOpaque,
            .skin_palette_offset = 24},
    };
    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    return expect(build_r5_gameplay_scene_snapshot(inputs, snapshot, diagnostics),
               diagnostics.c_str()) &&
        expect(snapshot.instances.size() == 2 && snapshot.draws.size() == 2 &&
                snapshot.indirect_draws.size() == 2,
            "one dense instance, draw, and fallback command must be emitted per input") &&
        expect(snapshot.instances[0].world_row0[3] == 10 &&
                snapshot.instances[0].world_row1[3] == 20 &&
                snapshot.instances[0].world_row2[3] == 30,
            "X-Ray row-vector transforms must be transposed into shader affine rows") &&
        expect(snapshot.instances[0].bounding_sphere ==
                std::array<float, 4>{10, 20, 30, 4},
            "world-space draw bounds must cross the gameplay ABI unchanged") &&
        expect(snapshot.draws[0].vertex_offset ==
                std::bit_cast<std::uint32_t>(-4),
            "signed base vertices must retain their exact ABI bits") &&
        expect(snapshot.draws[1].instance_index == 1 &&
                snapshot.instances[1].skin_palette_offset == 24,
            "draws must reference their dense instances and skin palettes") &&
        expect(snapshot.indirect_draws[0].first_instance == 0 &&
                snapshot.indirect_draws[1].first_instance == 1,
            "fallback commands must retain draw identity for DrawIndex lookup") &&
        expect(snapshot.indirect_draws[0].first_vertex == 0 &&
                snapshot.indirect_draws[1].first_vertex == 0,
            "vertex-pulled draws must begin SV_VertexID at the local index ordinal");
}

bool rejects_invalid_draws_transactionally()
{
    R5GameplaySceneSnapshot snapshot;
    snapshot.draws.push_back({});
    R5GameplayDrawInput input;
    input.geometry_index = 1;
    input.index_count = 3;
    input.world = transform(0, 0, 0);
    input.previous_world = input.world;
    input.world[5] = std::numeric_limits<float>::quiet_NaN();
    std::string diagnostics;
    return expect(!build_r5_gameplay_scene_snapshot(
                      std::span<const R5GameplayDrawInput>(&input, 1),
                      snapshot, diagnostics),
               "non-finite scene inputs must fail") &&
        expect(snapshot.draws.size() == 1,
            "failed publication must retain the prior snapshot") &&
        expect(diagnostics.find("non-finite") != std::string::npos,
            "invalid transforms must produce useful diagnostics");
}

R5GameplayDrawInput static_draw(std::uint32_t geometry)
{
    R5GameplayDrawInput input;
    input.geometry_index = geometry;
    input.material_index = 2;
    input.index_count = 3;
    input.world = transform(0, 0, 0);
    input.previous_world = input.world;
    return input;
}

bool runtime_rebuild_omits_only_invalid_draws()
{
    const std::array<R5CanonicalVertex, 3> vertices = {};
    const std::array<std::uint32_t, 3> indices = {0, 1, 2};
    const std::array<std::uint32_t, 3> bad_indices = {0, 1, 3};
    const auto dynamic_draw = [&](std::span<const std::uint32_t> stream)
    {
        R5GameplayDrawInput input = static_draw(R5GameplayInvalidIndex);
        input.dynamic_canonical_vertices = vertices;
        input.dynamic_indices = stream;
        return input;
    };
    std::vector<R5GameplayDrawInput> inputs = {static_draw(10), static_draw(11),
        dynamic_draw(bad_indices), dynamic_draw(indices), static_draw(12)};
    inputs[1].world[5] = std::numeric_limits<float>::quiet_NaN();

    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    if (!expect(rebuild_r5_gameplay_scene_snapshot(inputs, snapshot, diagnostics),
            "invalid draws must not reject the frame") ||
        !expect(snapshot.omitted_draws == 2 &&
                diagnostics.find("draw 1 has a non-finite") != std::string::npos,
            "omissions must be counted and the first one described") ||
        !expect(snapshot.draws.size() == 3 && snapshot.instances.size() == 3 &&
                snapshot.indirect_draws.size() == 3,
            "every valid draw must survive") ||
        !expect(snapshot.draws[0].geometry_index == 10 &&
                snapshot.draws[1].geometry_index == 0 &&
                snapshot.draws[2].geometry_index == 12,
            "surviving draws must keep their order and geometry") ||
        !expect(snapshot.dynamic_vertices.size() == vertices.size() &&
                snapshot.dynamic_indices.size() == indices.size() &&
                snapshot.dynamic_geometries.size() == 1 &&
                snapshot.dynamic_geometries[0].position_offset_bytes == 0,
            "a partially written draw must leave no dynamic data behind"))
    {
        return false;
    }
    for (std::uint32_t index = 0; index != 3; ++index)
    {
        if (!expect(snapshot.draws[index].instance_index == index &&
                    snapshot.indirect_draws[index].first_instance == index,
                "surviving draws must reference dense instances"))
        {
            return false;
        }
    }
    return expect(rebuild_r5_gameplay_scene_snapshot(
                      std::span(inputs).first(1), snapshot, diagnostics) &&
                snapshot.omitted_draws == 0 && diagnostics.empty(),
        "a clean rebuild must clear the omission report");
}

bool dynamic_draws_count_their_indices_from_those_of_the_frame()
{
    std::vector<R5CanonicalVertex> vertices(R5GameplayMaxDynamicVertices);
    const std::array<std::uint32_t, 3> indices = {0, 1, R5GameplayMaxDynamicVertices - 1};
    R5GameplayDrawInput input = static_draw(R5GameplayInvalidIndex);
    input.dynamic_canonical_vertices = vertices;
    input.dynamic_indices = indices;
    const std::array inputs = {input, static_draw(7), input};
    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    if (!expect(build_r5_gameplay_scene_snapshot(inputs, snapshot, diagnostics),
            diagnostics.c_str()) ||
        !expect(snapshot.draws[0].first_index == 0 && snapshot.draws[1].first_index == 0 &&
                snapshot.draws[2].first_index == 3 && snapshot.dynamic_indices.back() == 0xffff,
            "a draw must find its own indices among those of the frame"))
    {
        return false;
    }
    vertices.emplace_back();
    input.dynamic_canonical_vertices = vertices;
    return expect(!build_r5_gameplay_scene_snapshot(std::span(&input, 1), snapshot, diagnostics) &&
            diagnostics.find("16-bit") != std::string::npos,
        "a draw must not have vertices that its indices cannot reach");
}

bool omits_draws_with_unusable_resources()
{
    const std::vector<R5GameplayDrawInput> inputs = {
        static_draw(10), static_draw(11), static_draw(12)};
    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    rebuild_r5_gameplay_scene_snapshot(inputs, snapshot, diagnostics);
    const std::uint32_t omitted = omit_unusable_r5_gameplay_draws(snapshot,
        [](const R5SceneDraw& draw) { return draw.geometry_index != 11; });
    return expect(omitted == 1 &&
                snapshot.draws.size() == 2 && snapshot.indirect_draws.size() == 2 &&
                snapshot.frame.rain_simulation[1] == 2,
               "the unusable draw must be removed from every draw count") &&
        expect(snapshot.draws[1].geometry_index == 12 &&
                snapshot.draws[1].instance_index == 2 &&
                snapshot.instances.size() == 3,
            "later draws must keep pointing at their own instance") &&
        expect(snapshot.indirect_draws[1].first_instance == 1,
            "fallback commands must follow the compacted draw order");
}

bool transposes_row_vector_frame_matrices_for_hlsl()
{
    const float source[] = {
        0, 1, 2, 3,
        4, 5, 6, 7,
        8, 9, 10, 11,
        12, 13, 14, 15,
    };
    const std::array<float, 16> expected = {
        0, 4, 8, 12,
        1, 5, 9, 13,
        2, 6, 10, 14,
        3, 7, 11, 15,
    };
    std::array<float, 16> shader_matrix{};
    store_r5_gameplay_matrix(source, shader_matrix);
    return expect(shader_matrix == expected,
        "row-vector frame matrices must be transposed for mul(matrix, vector)");
}

using Vec3 = std::array<double, 3>;

struct TestCamera
{
    Vec3 position;
    Vec3 right;
    Vec3 up;
    Vec3 forward;

    Vec3 world(double x, double y, double z) const
    {
        Vec3 result = position;
        for (std::size_t axis = 0; axis != 3; ++axis)
            result[axis] += right[axis] * x + up[axis] * y + forward[axis] * z;
        return result;
    }
};

// Level-scale coordinates: translation is what exposes a badly conditioned
// float inverse.
TestCamera reference_camera()
{
    const double yaw = 0.7;
    const double pitch = -0.3;
    const double cy = std::cos(yaw), sy = std::sin(yaw);
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    return {{250., 20., -430.}, {cy, 0., -sy}, {-sy * sp, cp, -cy * sp},
        {sy * cp, sp, cy * cp}};
}

// Row-vector view-projection with the engine's near plane and the clip-space Y
// flip that R5RenderInterface applies for Vulkan.
std::array<float, 16> test_view_projection(
    const TestCamera& camera, double vertical_fov_degrees)
{
    constexpr double near_plane = .005;
    constexpr double far_plane = 500.;
    const double cotangent =
        1. / std::tan(vertical_fov_degrees * 3.14159265358979323846 / 360.);
    const double q = far_plane / (far_plane - near_plane);
    const auto offset = [&](const Vec3& axis) {
        return -(axis[0] * camera.position[0] + axis[1] * camera.position[1] +
            axis[2] * camera.position[2]);
    };
    std::array<float, 16> result = {};
    for (std::size_t row = 0; row != 4; ++row)
    {
        const auto component = [&](const Vec3& axis) {
            return row == 3 ? offset(axis) : axis[row];
        };
        const double w = component(camera.forward);
        result[row * 4 + 0] = static_cast<float>(
            component(camera.right) * cotangent * 9. / 16.);
        result[row * 4 + 1] = static_cast<float>(component(camera.up) * -cotangent);
        result[row * 4 + 2] = static_cast<float>(
            w * q - (row == 3 ? near_plane * q : 0.));
        result[row * 4 + 3] = static_cast<float>(w);
    }
    return result;
}

// Mirrors r5_unproject in common/abi_types.hlsl.
Vec3 unproject(const std::array<float, 16>& inverse, float x, float y, float depth)
{
    const float input[] = {x, y, 1.f - depth, 1.f};
    std::array<float, 4> world = {};
    for (std::size_t row = 0; row != 4; ++row)
    {
        for (std::size_t column = 0; column != 4; ++column)
            world[row] += inverse[row * 4 + column] * input[column];
    }
    return {world[0] / world[3], world[1] / world[3], world[2] / world[3]};
}

double distance(const Vec3& left, const Vec3& right)
{
    return std::hypot(left[0] - right[0], left[1] - right[1], left[2] - right[2]);
}

bool round_trips_depth(double vertical_fov_degrees, float depth_scale,
    std::initializer_list<double> view_depths)
{
    const TestCamera camera = reference_camera();
    const std::array<float, 16> matrix =
        test_view_projection(camera, vertical_fov_degrees);
    std::array<float, 16> inverse = {};
    if (!expect(store_r5_gameplay_inverse_matrix(matrix.data(), inverse),
            "a perspective view-projection must be invertible"))
    {
        return false;
    }
    bool passed = true;
    for (double view_depth : view_depths)
    {
        for (double side : {-.3, 0., .3})
        {
            const Vec3 world = camera.world(
                side * view_depth, -side * .5 * view_depth, view_depth);
            std::array<double, 4> clip = {};
            for (std::size_t column = 0; column != 4; ++column)
            {
                clip[column] = matrix[12 + column];
                for (std::size_t row = 0; row != 3; ++row)
                    clip[column] += world[row] * matrix[row * 4 + column];
            }
            const float stored_depth =
                static_cast<float>(clip[2] / clip[3] * depth_scale);
            const Vec3 reconstructed = unproject(inverse,
                static_cast<float>(clip[0] / clip[3]),
                static_cast<float>(clip[1] / clip[3]), stored_depth / depth_scale);
            // One D32 step spans view_depth^2 / near * 2^-24 metres here.
            const double tolerance =
                .002 + view_depth * view_depth / .005 * 0x1p-24 * 2.;
            const double error = distance(world, reconstructed);
            if (error > tolerance)
            {
                std::cerr << "view depth " << view_depth << ": error " << error
                          << " m, tolerance " << tolerance << " m\n";
                passed = false;
            }
        }
    }
    return passed;
}

bool reconstructs_world_positions_from_depth()
{
    return expect(round_trips_depth(67., 1.f, {.2, 1., 5., 20., 40., 100., 160., 400.}),
               "world pixels must round-trip through depth at every distance") &&
        // XRAY_R5_HUD_DEPTH_SCALE, with the default HUD and camera HUD FOVs.
        expect(round_trips_depth(83. * .45, .02f, {.05, .2, .5, 1.}),
            "HUD pixels must round-trip through their compressed depth range") &&
        expect(round_trips_depth(83., .02f, {.05, .2, .5, 1.}),
            "camera-attached HUD pixels must round-trip through their own projection");
}

bool reconstructs_far_plane_directions()
{
    const TestCamera camera = reference_camera();
    const std::array<float, 16> matrix = test_view_projection(camera, 67.);
    std::array<float, 16> inverse = {};
    if (!expect(store_r5_gameplay_inverse_matrix(matrix.data(), inverse),
            "a perspective view-projection must be invertible"))
    {
        return false;
    }
    const double tangent = std::tan(67. * 3.14159265358979323846 / 360.);
    const Vec3 expected = camera.world(.6 * tangent * 16. / 9., -.4 * tangent, 1.);
    const Vec3 far_point = unproject(inverse, .6f, .4f, 1.f);
    const double scale = distance(expected, camera.position) /
        distance(far_point, camera.position);
    Vec3 on_ray = camera.position;
    for (std::size_t axis = 0; axis != 3; ++axis)
        on_ray[axis] += (far_point[axis] - camera.position[axis]) * scale;
    // Half a pixel at 1080p; more makes the sky crawl as the camera moves.
    return expect(distance(on_ray, expected) < .0006,
        "far-plane pixels must yield stable sky directions");
}

bool places_sky_sprites_on_the_screen()
{
    // A camera at (1, 0, 0) that looks along z; clip-space y points down.
    const std::array<float, 16> camera = {1, 0, 0, -1, 0, -1, 0, 0, 0, 0, 1, -.1f, 0, 0, 1, 0};
    const auto sprite = [&](float distance) {
        return r5_screen_sprite(camera, {3, 5, distance}, {1, 0, 0}, {0, -1, 0});
    };
    return expect(sprite(10) == std::array<float, 4>{.2f, -.5f, .1f, .1f},
               "a sky sprite must keep its place and size on the screen") &&
        expect(sprite(-10) == std::array<float, 4>{},
            "a sprite behind the camera must have no size");
}

bool rejects_singular_view_projections()
{
    const std::array<float, 16> singular = {};
    std::array<float, 16> inverse = {42.f};
    return expect(!store_r5_gameplay_inverse_matrix(singular.data(), inverse) &&
            inverse[0] == 42.f,
        "a singular matrix must be rejected without touching the output");
}

bool canonicalizes_r4_static_vertices()
{
    VertexDeferredStaticLmh source;
    source.position[0] = 3.f;
    source.position[1] = 4.f;
    source.position[2] = 5.f;
    source.normal = 0xff80ff80u;
    source.tangent = 0x80ff2010u;
    source.binormal = 0x403040ffu;
    source.texcoord[0] = 1024;
    source.texcoord[1] = -2048;
    source.lightmap_hemi[0] = 8192;
    source.lightmap_hemi[1] = 16384;

    R5CanonicalVertex vertex;
    const float expected_u =
        (1024.f + 128.f / 255.f) * (32.f / 32768.f);
    const float expected_v =
        (-2048.f + 64.f / 255.f) * (32.f / 32768.f);
    return expect(canonicalize_r5_gameplay_vertex(
                      vertex_deferred_static_lmh_layout(),
                      reinterpret_cast<const std::byte*>(&source), vertex),
               "packed R4 static vertices must be canonicalizable") &&
        expect(vertex.position == std::array<float, 3>{3, 4, 5},
            "canonical positions must retain their source values") &&
        expect(vertex.normal_hemi == 0xff80ff80u,
            "D3DCOLOR normals and hemisphere must retain their canonical packed bytes") &&
        expect(std::abs(vertex.uv0[0] - expected_u) < .00001f &&
                std::abs(vertex.uv0[1] - expected_v) < .00001f,
            "packed base UVs must retain tangent/binormal fractional offsets") &&
        expect(vertex.tangent_lod_factor == 0x001020ffu &&
                vertex.binormal_lod_opacity == 0xffff4030u,
            "tangents must keep their bytes in x, y, z order, and the LOD defaults") &&
        expect(vertex.lod_uv1 == std::array<float, 2>{.25f, .5f},
            "packed lightmap UVs must retain R4's 1/32768 quantization") &&
        expect(sizeof(R5CanonicalVertex) == 48,
            "the pulled gameplay vertex must retain the LOD blend payload");
}

bool moves_the_noise_at_its_own_rate()
{
    R5ScreenEffects effects;
    effects.noise_fps = 10.f;
    int calls = 0;
    const auto random = [&calls](std::uint32_t count) {
        ++calls;
        return static_cast<std::uint32_t>(calls) % count;
    };
    R5NoiseShift noise;
    const std::array<std::uint32_t, 2> tile = r4_noise_tile(effects, 256, 128);
    const auto first = noise.advance(effects, .02f, tile, random);
    // Two values for each move, and a move every tenth of a second.
    const bool held = noise.advance(effects, .05f, tile, random) == first && calls == 2;
    const bool moved = noise.advance(effects, .05f, tile, random) != first && calls == 4;
    noise.advance(effects, 1000.f, tile, random);
    noise.advance(effects, .001f, tile, random);
    return expect(tile == std::array<std::uint32_t, 2>{256, 128},
               "noise at scale 1 must cover one pixel for each texel") &&
        expect(held && moved, "the noise must move at its frame rate") &&
        expect(calls == 6, "a long pause must move the noise once");
}

bool canonicalizes_r4_model_tangents()
{
    VertexDeferredModel source = {};
    source.normal[1] = 1.f;
    source.tangent[2] = 1.f;
    source.binormal[0] = -1.f;
    R5CanonicalVertex vertex;
    return expect(canonicalize_r5_gameplay_vertex(vertex_deferred_model_layout(),
                      reinterpret_cast<const std::byte*>(&source), vertex),
               "model vertices must be canonicalizable") &&
        expect(vertex.tangent_lod_factor == 0x00ff8080u &&
                vertex.binormal_lod_opacity == 0xff808000u,
            "model tangents must be packed like normals");
}

bool finds_the_lightmap_in_r4_texture_lists()
{
    constexpr std::string_view level = "brick\\brick_kirpich,lmap#1_1,lmap#1_2";
    constexpr std::string_view terrain = "terrain\\terrain_escape,terrain\\terrain_escape_lm";
    return expect(r4_listed_texture(level, 0) == "brick\\brick_kirpich" &&
                   r4_listed_texture(level, 1) == "lmap#1_1" &&
                   r4_listed_texture(level, 2) == "lmap#1_2" &&
                   r4_listed_texture(level, 3).empty(),
               "a texture list must separate all of its names") &&
        expect(r4_hemisphere_lightmap(level) == "lmap#1_2",
            "the third name of a level list holds the baked hemisphere") &&
        expect(r4_listed_texture(terrain, 0) == "terrain\\terrain_escape" &&
                r4_hemisphere_lightmap(terrain).empty(),
            "the sun shadow of terrain is not a hemisphere") &&
        expect(r4_listed_texture("wood\\wood_a", 0) == "wood\\wood_a" &&
                r4_hemisphere_lightmap("wood\\wood_a").empty() &&
                r4_hemisphere_lightmap("a,b,c").empty() && r4_listed_texture("", 0).empty(),
            "only a third texture named lmap is a hemisphere");
}

bool preserves_r4_tree_vertex_and_instance_semantics()
{
    VertexTree source;
    source.position[0] = 2.f;
    source.position[1] = 8.f;
    source.position[2] = -3.f;
    source.normal_hemi = 0xc080ff80u;
    source.texcoord[0] = 2048;
    source.texcoord[1] = -1024;
    source.texcoord[2] = 512;

    R5CanonicalVertex vertex;
    if (!expect(canonicalize_r5_gameplay_vertex(vertex_tree_layout(),
                    reinterpret_cast<const std::byte*>(&source), vertex),
            "packed R4 tree vertices must be canonicalizable") ||
        !expect(vertex.uv0 == std::array<float, 2>{1.f, -.5f} &&
                std::abs(vertex.vegetation_rigidity - .25f) < .00001f,
            "tree UV and rigidity must retain R4's 1/2048 quantization"))
    {
        return false;
    }

    R5GameplayDrawInput input;
    input.geometry_index = 9;
    input.material_index = 5;
    input.world = transform(10, 20, 30);
    input.previous_world = input.world;
    input.bounding_sphere = {10, 25, 30, 8};
    input.vegetation_color_scale = {1, 2, 3, 4};
    input.vegetation_color_bias = {5, 6, 7, 8};
    input.index_count = 6;
    input.family = R5GameplayShaderFamily::Tree;
    input.flags = R5GameplayDrawTreeStatic;
    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    return expect(build_r5_gameplay_scene_snapshot(
                      std::span<const R5GameplayDrawInput>(&input, 1),
                      snapshot, diagnostics),
               diagnostics.c_str()) &&
        expect(snapshot.instances[0].world_row1[3] == 20.f,
            "tree base height must survive affine instance packing") &&
        expect(snapshot.instances[0].vegetation_color_scale ==
                    input.vegetation_color_scale &&
                snapshot.instances[0].vegetation_color_bias ==
                    input.vegetation_color_bias,
            "tree color scale and bias must cross the scene ABI") &&
        expect((snapshot.draws[0].flags & R5GameplayDrawTreeStatic) != 0,
            "static-tree transform selection must cross the draw ABI");
}

bool preserves_detail_wind_bucket_parameters()
{
    R5GameplayDrawInput input;
    input.geometry_index = 13;
    input.material_index = 6;
    input.world = transform(4, 5, 6);
    input.previous_world = input.world;
    input.bounding_sphere = {4, 6, 6, 2};
    input.vegetation_color_scale = {.1f, 0.f, -.2f, .75f};
    input.vegetation_color_bias = {1.f / 5.f, 1.f / 7.f,
        1.f / 3.f, 4.5f};
    input.index_count = 12;
    input.family = R5GameplayShaderFamily::Detail;

    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    return expect(build_r5_gameplay_scene_snapshot(
                      std::span<const R5GameplayDrawInput>(&input, 1),
                      snapshot, diagnostics),
               diagnostics.c_str()) &&
        expect(snapshot.draws[0].family_index ==
                    static_cast<std::uint32_t>(R5GameplayShaderFamily::Detail),
            "detail draws must retain their merged vegetation family selector") &&
        expect(snapshot.instances[0].vegetation_color_scale ==
                    input.vegetation_color_scale &&
                snapshot.instances[0].vegetation_color_bias ==
                    input.vegetation_color_bias,
            "detail wind bucket and hemisphere parameters must cross the scene ABI");
}

bool builds_transient_hud_geometry_transactionally()
{
    // Geometry that exists for one frame only.
    const VertexDeferredModel vertices[] = {
        {.position = {-1.f, -2.f, -3.f, 1.f}, .normal = {1.f, 0.f, 0.f},
            .texcoord = {.1f, .2f}},
        {.position = {4.f, 5.f, 6.f, 1.f}, .normal = {0.f, 0.f, -1.f},
            .texcoord = {.3f, .4f}},
        {.position = {7.f, 8.f, 9.f, 1.f}, .normal = {0.f, -1.f, 0.f},
            .texcoord = {.5f, .6f}},
    };
    const std::uint32_t indices[] = {0, 2, 1};
    R5GameplayDrawInput input;
    input.material_index = 4;
    input.world = transform(0, 0, 0);
    input.previous_world = input.world;
    input.index_count = std::size(indices);
    input.family = R5GameplayShaderFamily::Hud;
    input.flags = 1;
    input.dynamic_vertex_layout = vertex_deferred_model_layout();
    input.dynamic_vertex_bytes = std::as_bytes(std::span(vertices));
    input.dynamic_indices = indices;

    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    if (!expect(build_r5_gameplay_scene_snapshot(
                    std::span<const R5GameplayDrawInput>(&input, 1),
                    snapshot, diagnostics),
            diagnostics.c_str()))
    {
        return false;
    }
    const R5SceneDraw& draw = snapshot.draws.front();
    const R5GpuGeometryRecord& geometry =
        snapshot.dynamic_geometries.front();
    if (!expect(snapshot.dynamic_geometries.size() == 1 &&
                snapshot.dynamic_vertices.size() == std::size(vertices) &&
                snapshot.dynamic_indices ==
                    std::vector<std::uint16_t>{0, 2, 1},
            "one canonical transient mesh must be emitted") ||
        !expect((draw.flags & R5GameplayDrawDynamicGeometry) != 0 &&
                (draw.flags & R5GameplayDrawDomainMask) == 1 &&
                draw.geometry_index == 0,
            "transient HUD draws must retain their domain and select the dynamic buffers") ||
        !expect(geometry.position_offset_bytes == 0 &&
                geometry.normal_offset_bytes == 12 &&
                geometry.uv0_offset_bytes == 16 &&
                geometry.vertex_stride_bytes == sizeof(R5CanonicalVertex),
            "transient geometry records must describe the canonical pulled vertex") ||
        !expect(snapshot.dynamic_vertices[0].position ==
                    std::array<float, 3>{-1, -2, -3} &&
                snapshot.dynamic_vertices[0].uv0 ==
                    std::array<float, 2>{.1f, .2f} &&
                snapshot.dynamic_vertices[0].normal_hemi == 0xff8080ffu &&
                snapshot.dynamic_vertices[1].normal_hemi == 0xff008080u &&
                snapshot.dynamic_vertices[2].normal_hemi == 0xff800080u,
            "HUD vertices must retain position, UV, and their normals"))
    {
        return false;
    }

    const R5GameplaySceneSnapshot published = snapshot;
    input.dynamic_indices =
        std::span<const std::uint32_t>(indices, std::size(indices) - 1);
    return expect(!build_r5_gameplay_scene_snapshot(
                      std::span<const R5GameplayDrawInput>(&input, 1),
                      snapshot, diagnostics),
               "a mismatched transient index stream must fail") &&
        expect(snapshot.draws.size() == published.draws.size() &&
                snapshot.dynamic_vertices.size() ==
                    published.dynamic_vertices.size(),
            "failed transient publication must retain the prior snapshot");
}

bool draws_near_grass_first()
{
    // Three kinds of grass, each from near to far already.
    std::vector<R5GpuGrassBlade> blades;
    for (const float z : {12.f, 40.f, 11.f, 30.f, -10.5f})
        blades.push_back({.position = {3.f, 1.f, z}});
    std::vector<R5GpuGrassRun> runs;
    for (std::uint32_t blade = 0; blade != blades.size(); ++blade)
        runs.push_back({.first_blade = blade, .blade_count = 1, .index_count = blade});
    sort_r5_grass_runs(runs, blades, {3.f, 1.f, 10.f, 0.f});
    const auto order = [&runs](std::size_t place) { return runs[place].first_blade; };
    return expect(order(0) == 2 && order(1) == 0 && order(2) == 3 && order(3) == 4 && order(4) == 1 &&
                   runs[4].index_count == 1,
        "the runs of all grass must come from near to far");
}

bool clamps_draws_to_the_gpu_limit()
{
    constexpr std::size_t limit = R5GameplayMaxDraws;
    const R5GameplayDrawCounts fits =
        clamp_r5_gameplay_draws({100, 20, 30, limit - 150});
    const R5GameplayDrawCounts details_overflow =
        clamp_r5_gameplay_draws({100, 20, 30, limit});
    const R5GameplayDrawCounts everything_overflows =
        clamp_r5_gameplay_draws({limit - 10, 4, 100, 100});
    const R5GameplayDrawCounts casters_overflow =
        clamp_r5_gameplay_draws({100, 20, 30, 40, limit});
    return expect(fits.total() == limit && fits.details == limit - 150,
               "a scene at the limit must keep every draw") &&
        expect(details_overflow.total() == limit &&
                details_overflow.world == 100 && details_overflow.lods == 20 &&
                details_overflow.particles == 30,
            "grass must be dropped before world, HUD, LOD, and particle draws") &&
        expect(everything_overflows.world == limit - 10 &&
                everything_overflows.lods == 4 &&
                everything_overflows.particles == 6 &&
                everything_overflows.details == 0,
            "a severe overflow must keep the world and never exceed the limit") &&
        expect(casters_overflow.total() == limit && casters_overflow.world == 100 &&
                casters_overflow.lods == 20 && casters_overflow.particles == 30 &&
                casters_overflow.details == 40,
            "unseen casters must be dropped before anything visible");
}

// The trunk of a tree is on the screen, and its crown is above it. The camera
// leaves the crown out, so the pass of a light must still reach it.
bool lights_reach_the_unseen_part_of_an_lod()
{
    R5StaticVisits visits;
    constexpr std::array<char, 2> children = {'t', 'c'};
    const char lod = 'l';
    std::string queued;
    const auto pass = [&](std::string_view view, bool billboard = true) {
        return visits.visit_lod(&lod, billboard, true,
            [&] { queued += lod; return true; },
            [&] {
                for (const char& child : children)
                {
                    bool first = false;
                    if (view.find(child) != view.npos && visits.mark(&child, true, first) && first)
                        queued += child;
                }
            });
    };
    if (!expect(pass("t") && queued == "lt", "the camera must queue what it sees") ||
        !expect(pass("tc") && queued == "ltc", "a light must add the unseen part once") ||
        !expect(pass("tc") && queued == "ltc", "nothing may enter a frame twice"))
    {
        return false;
    }
    visits.next_frame();
    queued.clear();
    return expect(pass("c", false) && queued == "c", "a near tree has no billboard") &&
        expect(pass("t") && queued == "clt", "each frame must start anew");
}

bool preserves_canonical_lod_geometry_transactionally()
{
    std::array<R5CanonicalVertex, 4> vertices = {};
    for (std::size_t index = 0; index != vertices.size(); ++index)
    {
        vertices[index].position = {
            static_cast<float>(index), 2.f, 3.f};
        vertices[index].uv0 = {.1f, .2f};
        vertices[index].lod_uv1 = {.7f, .8f};
        vertices[index].tangent_lod_factor = 0x40000000U;
        vertices[index].binormal_lod_opacity = 0xc0000000U;
        vertices[index].lod_hemi = 1.5f;
    }
    const std::array<std::uint32_t, 6> indices = {0, 1, 2, 2, 1, 3};
    R5GameplayDrawInput input;
    input.material_index = 12;
    input.world = transform(0, 0, 0);
    input.previous_world = input.world;
    input.bounding_sphere = {4, 5, 6, 7};
    input.index_count = static_cast<std::uint32_t>(indices.size());
    input.family = R5GameplayShaderFamily::Lod;
    input.dynamic_canonical_vertices = vertices;
    input.dynamic_indices = indices;

    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    return expect(build_r5_gameplay_scene_snapshot(
                      std::span<const R5GameplayDrawInput>(&input, 1),
                      snapshot, diagnostics),
               diagnostics.c_str()) &&
        expect(snapshot.dynamic_vertices == std::vector<R5CanonicalVertex>(
                    vertices.begin(), vertices.end()),
            "LOD facet blend data must cross the canonical dynamic stream unchanged") &&
        expect(snapshot.dynamic_indices ==
                    std::vector<std::uint16_t>(indices.begin(), indices.end()),
            "LOD quads must become graph triangle-list indices") &&
        expect(snapshot.draws[0].family_index ==
                    static_cast<std::uint32_t>(R5GameplayShaderFamily::Lod),
            "LOD draws must retain their merged surface family selector");
}

// Three passes and a part of the last one run only in this area.
bool finds_the_distorted_part_of_the_screen()
{
    constexpr std::array<std::uint32_t, 3> indices = {0, 1, 2};
    R5GameplaySceneSnapshot scene;
    R5GpuFrameData frame;
    frame.resolution_and_inverse = {1000, 500, .001f, .002f};
    frame.camera_position = {10, 0, 0, 1};
    // The world: a camera at x = 10 that looks along z, with a view of 90 degrees.
    frame.view_projection = {1, 0, 0, -10, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0};
    // The hands: from the camera, and half as wide.
    frame.hud_view_projection = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0};
    const auto area = [&](std::uint32_t domain, float moved, float z, bool distorts = true) {
        std::array<R5CanonicalVertex, 3> vertices;
        vertices[0].position = {0, 0, z};
        vertices[1].position = {1, 0, z};
        vertices[2].position = {0, 1, 4};
        R5GameplayDrawInput draw;
        draw.material_index = 0;
        draw.world = transform(moved, 0, 0);
        draw.previous_world = draw.world;
        draw.index_count = 3;
        draw.dynamic_canonical_vertices = vertices;
        draw.dynamic_indices = indices;
        draw.flags = domain | (distorts ? r5_distortion_flags({}, R5TransparentKind::Particle) : 0U);
        std::string diagnostics;
        if (!rebuild_r5_gameplay_scene_snapshot(std::span(&draw, 1), scene, diagnostics))
            return std::array<float, 4>{-1, -1, -1, -1};
        scene.frame = frame;
        return r5_distortion_area(scene);
    };
    using Area = std::array<float, 4>;
    constexpr Area Screen = {0, 0, 1000, 500};
    // The vertices are at x / z = 0 and 1/4, and y / z = 0 and 1/4.
    const bool found = expect(area(0, 10, 4) == Area{499, 249, 626, 314},
            "a distorting draw must cover the pixels of its vertices and one more") &&
        expect(area(1, 10, 4) == Area{499, 249, 751, 376},
            "distortion in the hands must use their projection") &&
        expect(area(0, 9, 1) == Area{0, 249, 501, 314}, "the area must end at the screen") &&
        expect(area(0, 90, 4) == Area{}, "a draw beside the screen must distort nothing") &&
        expect(area(0, 10, -1) == Screen, "a draw around the camera can cover the screen") &&
        expect(area(0, 10, 4, false) == Area{}, "only the distortion stream distorts");
    scene.instances[0].bounding_sphere = {10, 0, 8, -1};
    scene.draws[0].flags = r5_distortion_flags({}, R5TransparentKind::Particle);
    const bool unknown = expect(r5_distortion_area(scene) == Screen,
        "a draw without bounds can cover the screen");
    scene.instances[0].bounding_sphere = {10, 0, 8, 2};
    const bool mesh = expect(r5_distortion_area(scene) == Area{332, 165, 668, 335},
        "a mesh must cover the pixels of its bounds");
    scene.frame.distortion_area = {10, 200, 990, 300};
    const bool source = expect(r5_distortion_source(scene.frame) == Area{0, 186, 1000, 314},
        "the copy of the scene must hold what the area can show");
    scene.draws[0].flags = r5_ordered_draw_flags(R5OrderedStream::Water, R5DrawBlend::Alpha);
    const bool all_water = expect(r5_water_source(scene) == Screen,
        "water without a box can cover the screen");
    // At x / z = 0 to 1/4 and y / z = 0, a wave more, and 1/160 of the screen and a pixel
    // to the sides.
    scene.water_boxes = {{{10.5f, 0, 6, 0}, {.5f, 0, 2, 0}}};
    const bool water = expect(r5_water_source(scene) == Area{491, 242, 634, 258},
        "the copy of the scene must hold what the water can show");
    scene.water_boxes = {{{90.5f, 0, 6, 0}, {.5f, 0, 2, 0}}};
    const bool no_water = expect(r5_water_source(scene) == Area{},
        "water beside the screen must copy nothing");
    scene.water_boxes.push_back({});
    const bool unknown_water = expect(r5_water_source(scene) == Screen,
        "water with an unknown box can cover the screen");
    scene.frame.visor[0] = 1;
    return found && unknown && mesh && source && all_water && water && no_water &&
        unknown_water &&
        expect(r5_distortion_area(scene) == Screen, "the glass of a mask covers the screen");
}

bool keeps_ordered_draws_at_the_tail_of_the_scene()
{
    const auto draw = [](std::uint32_t geometry, std::uint32_t flags) {
        R5GameplayDrawInput input;
        input.geometry_index = geometry;
        input.material_index = 0;
        input.world = transform(0, 0, 0);
        input.previous_world = input.world;
        input.index_count = 3;
        input.flags = flags;
        return input;
    };
    constexpr std::uint32_t wallmarks =
        r5_ordered_draw_flags(R5OrderedStream::Wallmarks, R5DrawBlend::Multiply2x);
    constexpr std::uint32_t transparent =
        r5_ordered_draw_flags(R5OrderedStream::Transparent, R5DrawBlend::Replace);
    const std::array inputs = {draw(5, 0), draw(6, 0),
        draw(9, wallmarks), draw(7, transparent),
        draw(3, wallmarks), draw(8, transparent)};
    const auto range_is = [](const R5GameplaySceneSnapshot& scene,
                              R5OrderedStream stream, std::uint32_t first, std::uint32_t end) {
        const R5DrawRange range = r5_stream_draws(scene.draws, stream);
        return range.first == first && range.end == end;
    };
    R5GameplaySceneSnapshot snapshot;
    std::string diagnostics;
    if (!expect(rebuild_r5_gameplay_scene_snapshot(inputs, snapshot, diagnostics),
            "ordered draws must build") ||
        !expect(snapshot.omitted_draws == 1 &&
                diagnostics.find("follows the draws of a later stream") != std::string::npos,
            "a draw behind a later stream must be omitted and reported") ||
        !expect(range_is(snapshot, R5OrderedStream::None, 0, 2) &&
                range_is(snapshot, R5OrderedStream::Wallmarks, 2, 3) &&
                range_is(snapshot, R5OrderedStream::Transparent, 3, 5) &&
                snapshot.draws.size() == 5 &&
                snapshot.draws[2].geometry_index == 9 &&
                snapshot.draws[3].geometry_index == 7 &&
                snapshot.draws[4].geometry_index == 8,
            "ordered draws must keep their submission order after the others"))
    {
        return false;
    }
    const std::uint32_t omitted = omit_unusable_r5_gameplay_draws(snapshot,
        [](const R5SceneDraw& record) {
            return record.geometry_index != 5 && record.geometry_index != 7;
        });
    return expect(omitted == 2 && range_is(snapshot, R5OrderedStream::None, 0, 1) &&
                range_is(snapshot, R5OrderedStream::Wallmarks, 1, 2) &&
                range_is(snapshot, R5OrderedStream::Transparent, 2, 3) &&
                snapshot.draws[1].geometry_index == 9 &&
                snapshot.draws[2].geometry_index == 8,
               "omitting draws must preserve the ordered tail") &&
        expect(range_is({}, R5OrderedStream::Wallmarks, 0, 0),
            "an empty scene has no ordered draws");
}

bool orders_and_blends_particles_like_r4()
{
    const auto is = [](std::string_view shader, R5DrawBlend blend, bool sorted) {
        const auto found = r5_particle_blend(shader);
        return found && found->blend == blend && found->sorted == sorted;
    };
    if (!expect(is("particles\\blend", R5DrawBlend::Alpha, true) &&
                is("ufp_shaders\\ufp_blend", R5DrawBlend::Alpha, true) &&
                is("particles\\add", R5DrawBlend::Add, false) &&
                is("particles\\xadd", R5DrawBlend::Add, false) &&
                is("particles\\alpha_add", R5DrawBlend::AlphaAdd, false) &&
                is("particles\\dark", R5DrawBlend::Multiply, false),
            "particle shaders must keep their shaders.xr blend and sorting") ||
        !expect(!r5_particle_blend("particles\\set") &&
                !r5_particle_blend("particles\\xdistort") &&
                !r5_particle_blend(""),
            "particles that are not blended into the scene must not be drawn"))
    {
        return false;
    }
    if (!expect(!r5_keeps_its_place({}) && !r5_keeps_its_place({.cutout = true}),
            "a character must wait for its texture") ||
        !expect(r5_keeps_its_place({.hud = true}) &&
                r5_keeps_its_place({.hud = true, .cutout = true}),
            "the hands and the weapon must not vanish") ||
        !expect(r5_keeps_its_place({.level = true}) &&
                !r5_keeps_its_place({.level = true, .cutout = true}),
            "a wall must not leave a gap, and leaves must not become solid") ||
        !expect(!r5_keeps_its_place({.hud = true, .ordered = true}) &&
                !r5_keeps_its_place({.level = true, .ordered = true}),
            "a surface over another one leaves no gap"))
    {
        return false;
    }
    if (!expect(r5_ordered_shader_flags("effects\\water") ==
                    r5_ordered_draw_flags(R5OrderedStream::Water, {}) &&
                r5_is_water(r5_ordered_shader_flags("effects\\waterstuden")) &&
                r5_draw_stream(r5_ordered_shader_flags("effects\\wallmarkblend")) ==
                    R5OrderedStream::Wallmarks &&
                r5_ordered_shader_flags("effects\\wallmark") == 0 &&
                r5_ordered_shader_flags("default") == 0,
            "level shaders must reach the stream that draws them") ||
        !expect(r5_transparent_surface("models\\window")->reflection == R5Reflection::Weapon &&
                !r5_transparent_surface("def_shaders\\def_trans_v")->sorted &&
                r5_draw_stream(r5_ordered_shader_flags("xwindow")) ==
                    R5OrderedStream::Transparent &&
                (r5_ordered_shader_flags("models\\pautina") & R5GameplayDrawSorted) != 0 &&
                r5_needs_baked_light(r5_ordered_shader_flags("def_shaders\\def_trans")) &&
                !r5_needs_baked_light(r5_ordered_shader_flags("models\\transparent")) &&
                r5_ordered_shader_flags("def_shaders\\def_aref") == 0,
            "forward surfaces must reach the transparent stream with their shaders.xr sorting") ||
        !expect(r5_distortion("models\\pautina")->texture == "pfx\\pfx_dist_glass" &&
                r5_distortion("models\\xdistort")->blend == R5DrawBlend::SourceColor &&
                r5_distortion("particles\\xdistort") && r5_distortion("particles\\xadd") &&
                !r5_distortion("particles\\add") && !r5_distortion("models\\window") &&
                r5_draw_stream(r5_distortion_flags({}, R5TransparentKind::Faded)) ==
                    R5OrderedStream::Distortion &&
                !r5_needs_baked_light(r5_distortion_flags({}, R5TransparentKind::Faded)),
            "shaders with an l_special element must reach the distortion mask") ||
        // selflight has the priority of a wall in shaders.xr, but its script draws nothing.
        !expect(r5_forward_only_shader("selflight", 1) &&
                !r5_forward_only_shader("models\\selflight", 1),
            "the bulb in the level must not hide the lamp that shines in the same place") ||
        !expect(r5_forward_only_shader("glass", 2) &&
                !r5_forward_only_shader("models\\window", 2) &&
                !r5_forward_only_shader("models\\xdistort", 3) &&
                !r5_forward_only_shader("models\\model", 1) &&
                !r5_forward_only_shader("effects\\water", 2) &&
                !r5_forward_only_shader("effects\\wallmarkmult", 2) &&
                !r5_forward_only_shader("hud\\p3d", 2),
            "a forward shader must not become opaque unless R5 draws it elsewhere") ||
        !expect(r4_shows_nothing("glass") && r4_shows_nothing("def_shaders\\def_add") &&
                r4_shows_nothing("selflight") && !r4_shows_nothing("models\\selflight") &&
                !r4_shows_nothing("models\\window") && !r4_shows_nothing("effects\\watercolba"),
            "only shaders that R4 does not show either may stay out without a message") ||
        // The settings of models\\model_aref, models\\model, and hud\\p3d in shaders.xr.
        !expect(r4_cuts_model(true, 128, false) && !r4_cuts_model(false, 32, false) &&
                !r4_cuts_model(true, 4, false) && !r4_cuts_model(true, 128, true),
            "a model must be cut exactly when its R4 blender does it"))
    {
        return false;
    }
    std::array<R5OrderedDrawKey, 7> keys = {{
        {.hud = true, .sorted = false, .distance_squared = 1},
        {.hud = false, .sorted = true, .distance_squared = 4},
        {.hud = false, .sorted = false, .distance_squared = 2},
        {.hud = false, .sorted = true, .distance_squared = 100},
        {.hud = true, .sorted = true, .distance_squared = 9},
        {.hud = false, .sorted = false, .distance_squared = 50},
        {.hud = true, .sorted = true, .distance_squared = 1},
    }};
    std::ranges::stable_sort(keys, r5_draws_before);
    std::array<float, 7> distances;
    std::ranges::transform(keys, distances.begin(), &R5OrderedDrawKey::distance_squared);
    return expect(distances == std::array<float, 7>{50, 2, 100, 4, 1, 9, 1} &&
                !keys[3].hud && keys[4].hud && !keys[4].sorted,
        "draws must go world before HUD, unsorted before sorted, far before near");
}

bool packs_draws_for_the_gpu()
{
    // The last instance and the last material that fit.
    const R5SceneDraw draw = {.geometry_index = 9, .instance_index = R5GpuDrawMaxIndex,
        .material_index = R5GpuDrawMaxIndex, .first_index = 70'000, .index_count = 12,
        .vertex_offset = 5,
        .family_index = static_cast<std::uint32_t>(R5GameplayShaderFamily::Particle),
        .flags = R5GameplayDrawLevel | 63U << 22U};
    R5GpuMaterialRecord material;
    material.base_texture = 16'383;
    const R5GpuDrawRecord solid = r5_gpu_draw(draw, 0x1234'5678'9abc'def0U, material);
    material.flags = R5GpuMaterialCutout;
    const std::uint32_t cutout = r5_gpu_draw(draw, 0, material).surface;
    material.flags |= R5GpuMaterialRelief;
    const std::uint32_t relief = r5_gpu_draw(draw, 0, material).surface;
    return expect(solid.vertex_address == 0x1234'5678'9abc'def0U &&
                   solid.instance_and_material == 0xffff'ffffU && solid.flags == draw.flags &&
                   solid.surface == (16'383U | 9U << 16U) && solid.first_index == 70'000 &&
                   solid.index_count == 12 && solid.vertex_offset == 5,
               "a draw must reach the GPU with all its numbers") &&
        expect(cutout == (solid.surface | R5GpuSurfaceCutout) &&
                   relief == (cutout | R5GpuSurfaceRelief),
            "a draw must say whether its surface has holes or a relief");
}

bool packs_r4_lighting_inputs()
{
    // gbuf_pack_hemi_mtl keeps floor(((material + .5) / 4) / 1.3333 * 31).
    const auto packed = [](float material) {
        return std::lround(r4_material_coordinate(material) * 31.f / 1.333333333f);
    };
    const std::array<float, 4> color = r4_unswizzled_vertex_color(1.f, .5f, 0.f, .25f);
    return expect(packed(0.f) == 2 && packed(1.f) == 8 && packed(2.f) == 14 &&
                    packed(3.f) == 20,
               "materials must keep the five bits of R4's G-buffer") &&
        expect(packed(6.f) == (139 & 31),
            "flora materials must wrap like R4's packed G-buffer value") &&
        expect(color == std::array<float, 4>{0.f, 127.f / 255.f, 1.f, 63.f / 255.f},
            "sky and cloud colors must exchange red and blue like R4 on DX11");
}

bool eases_exposure_like_r4()
{
    const auto near = [](float left, float right) { return std::abs(left - right) < 1e-5f; };
    constexpr float frame_time = 1.f / 60.f;
    const R5ExposureSettings anomaly = {
        .middle_gray = 1.5f, .low_luminance = .5f, .amount = 1.f, .adaptation = 10.f};
    R5ExposureFeedback feedback;
    feedback.advance(anomaly, frame_time);
    // phase_luminance: f_luminance_adapt starts at .5 and keeps 90% per frame.
    float weight = .9f * .5f + .1f * frame_time * 10.f;
    std::array<float, 4> parameters = feedback.advance(anomaly, frame_time);
    if (!expect(near(parameters[0], 1.5f) && near(parameters[1], 1.f) &&
                near(parameters[2], .5f) && near(parameters[3], weight),
            "a frame must use the parameters that R4 had at the end of the one before"))
    {
        return false;
    }
    // The device limits a frame to 0.1 s, so a hitch cannot overshoot.
    float largest = 0.f;
    for (int frame = 0; frame != 200; ++frame)
        largest = std::max(largest, feedback.advance(anomaly, .1f)[3]);
    for (int frame = 0; frame != 100; ++frame)
        parameters = feedback.advance(anomaly, 0.f);
    if (!expect(largest > .99f && largest <= 1.00001f, "long frames must not overshoot") ||
        !expect(parameters[3] < .001f, "a paused game must stop adapting"))
    {
        return false;
    }
    // Behind the loading screen, the brightness jumps to the picture. Afterwards it
    // adapts as before.
    feedback.advance(anomaly, frame_time, true);
    const float jump = feedback.advance(anomaly, frame_time)[3];
    const float after = feedback.advance(anomaly, frame_time)[3];
    if (!expect(jump == 1.f && after < .1f, "the brightness must jump only while the level loads"))
        return false;
    R5ExposureSettings settings;
    feedback.advance(settings, frame_time);
    parameters = feedback.advance(settings, frame_time);
    settings.amount = 0.f;
    feedback.advance(settings, frame_time);
    const std::array<float, 4> off = feedback.advance(settings, frame_time);
    return expect(near(parameters[0], 1.f) && near(parameters[1], .7f) &&
                    near(parameters[2], .58f),
               "r2_tonemap_amount must blend towards a scale of one") &&
        expect(near(off[0], 1.f) && near(off[1], 0.f) && near(off[2], 1.f),
            "r2_tonemap off must lead to a scale of one");
}
} // namespace r5_gameplay_scene_tests

int R5GameplaySceneTests(int, char**)
{
    using namespace r5_gameplay_scene_tests;

    return builds_dense_gpu_records_without_backend_handles() &&
            rejects_invalid_draws_transactionally() &&
            runtime_rebuild_omits_only_invalid_draws() &&
            dynamic_draws_count_their_indices_from_those_of_the_frame() &&
        omits_draws_with_unusable_resources() &&
            transposes_row_vector_frame_matrices_for_hlsl() &&
            reconstructs_world_positions_from_depth() &&
            reconstructs_far_plane_directions() &&
            rejects_singular_view_projections() &&
            places_sky_sprites_on_the_screen() &&
            canonicalizes_r4_static_vertices() &&
            canonicalizes_r4_model_tangents() &&
            moves_the_noise_at_its_own_rate() &&
            finds_the_lightmap_in_r4_texture_lists() &&
            preserves_r4_tree_vertex_and_instance_semantics() &&
            preserves_detail_wind_bucket_parameters() &&
            builds_transient_hud_geometry_transactionally() &&
            draws_near_grass_first() &&
            clamps_draws_to_the_gpu_limit() &&
            lights_reach_the_unseen_part_of_an_lod() &&
            packs_draws_for_the_gpu() &&
            packs_r4_lighting_inputs() &&
            eases_exposure_like_r4() &&
            preserves_canonical_lod_geometry_transactionally() &&
            keeps_ordered_draws_at_the_tail_of_the_scene() &&
            finds_the_distorted_part_of_the_screen() &&
            orders_and_blends_particles_like_r4() ?
        EXIT_SUCCESS : EXIT_FAILURE;
}
