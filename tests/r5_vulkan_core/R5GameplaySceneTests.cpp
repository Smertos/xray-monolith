#include "R5GameplayScene.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace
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

bool canonicalizes_r4_static_vertices()
{
    VertexDeferredStaticLmh source;
    source.position[0] = 3.f;
    source.position[1] = 4.f;
    source.position[2] = 5.f;
    source.normal = 0xff80ff80u;
    source.tangent = 0x80000000u;
    source.binormal = 0x40000000u;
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
        expect(vertex.lod_uv1 == std::array<float, 2>{.25f, .5f},
            "packed lightmap UVs must retain R4's 1/32768 quantization") &&
        expect(sizeof(R5CanonicalVertex) == 48,
            "the pulled gameplay vertex must retain the LOD blend payload");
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
    const VertexPositionTexcoord vertices[] = {
        {{-1.f, -2.f, -3.f}, {.1f, .2f}},
        {{4.f, 5.f, 6.f}, {.3f, .4f}},
        {{7.f, 8.f, 9.f}, {.5f, .6f}},
    };
    const std::uint32_t indices[] = {0, 2, 1};
    R5GameplayDrawInput input;
    input.material_index = 4;
    input.world = transform(0, 0, 0);
    input.previous_world = input.world;
    input.index_count = std::size(indices);
    input.family = R5GameplayShaderFamily::Hud;
    input.flags = 1;
    input.dynamic_vertex_layout = vertex_position_texcoord_layout();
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
    const R5GpuDrawRecord& draw = snapshot.draws.front();
    const R5GpuGeometryRecord& geometry =
        snapshot.dynamic_geometries.front();
    if (!expect(snapshot.dynamic_geometries.size() == 1 &&
                snapshot.dynamic_vertices.size() == std::size(vertices) &&
                snapshot.dynamic_indices ==
                    std::vector<std::uint32_t>{0, 2, 1},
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
                snapshot.dynamic_vertices[0].normal_hemi == 0xff80ff80u,
            "sampled HUD vertices must retain position and UV with a neutral lit normal"))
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

bool preserves_canonical_lod_geometry_transactionally()
{
    std::array<R5CanonicalVertex, 4> vertices = {};
    for (std::size_t index = 0; index != vertices.size(); ++index)
    {
        vertices[index].position = {
            static_cast<float>(index), 2.f, 3.f};
        vertices[index].uv0 = {.1f, .2f};
        vertices[index].lod_uv1 = {.7f, .8f};
        vertices[index].lod_factor = .25f;
        vertices[index].lod_opacity = .75f;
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
                    std::vector<std::uint32_t>(indices.begin(), indices.end()),
            "LOD quads must become graph triangle-list indices") &&
        expect(snapshot.draws[0].family_index ==
                    static_cast<std::uint32_t>(R5GameplayShaderFamily::Lod),
            "LOD draws must retain their merged surface family selector");
}
} // namespace

int main()
{
    return builds_dense_gpu_records_without_backend_handles() &&
            rejects_invalid_draws_transactionally() &&
            transposes_row_vector_frame_matrices_for_hlsl() &&
            canonicalizes_r4_static_vertices() &&
            preserves_r4_tree_vertex_and_instance_semantics() &&
            preserves_detail_wind_bucket_parameters() &&
            builds_transient_hud_geometry_transactionally() &&
            preserves_canonical_lod_geometry_transactionally() ?
        EXIT_SUCCESS : EXIT_FAILURE;
}
