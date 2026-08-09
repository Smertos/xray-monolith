#include "R5RenderGraph.h"
#include "R5RenderGraphLayout.h"
#include "R5RenderGraphRuntime.h"
#include "R5RenderGraphResources.h"
#include "R5RenderGraphRendering.h"
#include "R5RenderGraphSynchronization.h"
#include "R5RenderGraphShaderCompiler.h"
#include "R5RenderGraphShaderContract.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

bool has_overaligned_load(std::span<const std::byte> spirv,
    std::uint32_t maximum_alignment)
{
    if (spirv.size() % sizeof(std::uint32_t) != 0)
        return true;
    std::vector<std::uint32_t> words(
        spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), spirv.size());
    for (std::size_t index = 5; index < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[index] >> 16U);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[index] & 0xffffU);
        if (word_count == 0 || index + word_count > words.size())
            return true;
        constexpr std::uint16_t OpLoad = 61;
        constexpr std::uint32_t MemoryAccessAligned = 2U;
        if (opcode == OpLoad && word_count >= 6 &&
            (words[index + 4] & MemoryAccessAligned) != 0 &&
            words[index + 5] > maximum_alignment)
        {
            return true;
        }
        index += word_count;
    }
    return false;
}

bool has_builtin(std::span<const std::byte> spirv, std::uint32_t builtin)
{
    if (spirv.size() % sizeof(std::uint32_t) != 0)
        return false;
    std::vector<std::uint32_t> words(
        spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), spirv.size());
    for (std::size_t index = 5; index < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[index] >> 16U);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[index] & 0xffffU);
        if (word_count == 0 || index + word_count > words.size())
            return false;
        constexpr std::uint16_t OpDecorate = 71;
        constexpr std::uint32_t DecorationBuiltIn = 11U;
        if (opcode == OpDecorate && word_count >= 4 &&
            words[index + 2] == DecorationBuiltIn &&
            words[index + 3] == builtin)
        {
            return true;
        }
        index += word_count;
    }
    return false;
}

bool has_dont_flatten_selection(std::span<const std::byte> spirv)
{
    if (spirv.size() % sizeof(std::uint32_t) != 0)
        return false;
    std::vector<std::uint32_t> words(
        spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), spirv.size());
    for (std::size_t index = 5; index < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[index] >> 16U);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[index] & 0xffffU);
        if (word_count == 0 || index + word_count > words.size())
            return false;
        constexpr std::uint16_t OpSelectionMerge = 247;
        constexpr std::uint32_t SelectionControlDontFlatten = 2U;
        if (opcode == OpSelectionMerge && word_count >= 3 &&
            (words[index + 2] & SelectionControlDontFlatten) != 0)
        {
            return true;
        }
        index += word_count;
    }
    return false;
}

struct FilesystemShaderVfs
{
    static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
    {
        const auto& root = *static_cast<const std::filesystem::path*>(context);
        std::ifstream input(root / std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!input)
            return false;
        const std::streamsize size = input.tellg();
        if (size < 0)
            return false;
        input.seekg(0);
        bytes.resize(static_cast<std::size_t>(size));
        return size == 0 || input.read(reinterpret_cast<char*>(bytes.data()), size).good();
    }
};

struct MemoryShaderVfs
{
    static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
    {
        auto& self = *static_cast<MemoryShaderVfs*>(context);
        self.requests.emplace_back(path);
        const auto found = self.files.find(std::string(path));
        if (found == self.files.end())
            return false;
        bytes.assign(reinterpret_cast<const std::byte*>(found->second.data()),
                     reinterpret_cast<const std::byte*>(found->second.data() + found->second.size()));
        return true;
    }

    std::unordered_map<std::string, std::string> files;
    std::vector<std::string> requests;
};

bool load_document(std::filesystem::path& root, std::string_view path,
                   R5RenderGraphSourceDocument& document)
{
    std::vector<std::byte> bytes;
    if (!FilesystemShaderVfs::read(&root, path, bytes))
        return false;
    document.path = path;
    document.contents.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return true;
}

const R5RenderGraphShaderArtifact* artifact_for(
    std::span<const R5RenderGraphShaderArtifact> artifacts, std::string_view node_id)
{
    const auto found = std::ranges::find(artifacts, node_id, &R5RenderGraphShaderArtifact::node_id);
    return found == artifacts.end() ? nullptr : &*found;
}

const R5SpirvMetadata* stage_for(const R5RenderGraphShaderArtifact& artifact, R5ShaderStage stage)
{
    const auto found = std::ranges::find(artifact.stages, stage,
                                         &R5RenderGraphShaderStageArtifact::stage);
    return found == artifact.stages.end() ? nullptr : &found->metadata;
}

bool descriptor_matches(const R5SpirvMetadata& metadata, std::string_view name,
                        std::uint32_t descriptor_set, std::uint32_t array_count)
{
    return std::ranges::any_of(metadata.descriptors, [&](const auto& descriptor) {
        return descriptor.name == name && descriptor.descriptor_set == descriptor_set &&
               descriptor.array_count == array_count;
    });
}

bool compiles_json_driven_gameplay_abi_matrix()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphSourceDocument root_document;
    if (!expect(load_document(root, "r5/rendergraphs/validation/gameplay_abi.json", root_document),
                "the gameplay ABI validation root must be readable"))
    {
        return false;
    }

    R5RenderGraphDescription root_description;
    std::string diagnostics;
    if (!expect(parse_r5_render_graph_root(root_document, root_description, diagnostics),
                "the gameplay ABI validation root must parse"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    std::vector<R5RenderGraphSourceDocument> node_documents;
    for (const std::string& path : root_description.node_files)
    {
        R5RenderGraphSourceDocument document;
        if (!expect(load_document(root, path, document),
                    "every gameplay ABI node document must be readable"))
        {
            return false;
        }
        node_documents.push_back(std::move(document));
    }

    R5RenderGraphDescription description;
    if (!expect(parse_r5_render_graph(root_document, node_documents, description, diagnostics),
                "the modular gameplay ABI validation graph must parse"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    const std::vector<R5RenderGraphBuiltin> builtins = {
        {"builtin.draw_stream.ui", "draw_stream<ui>"},
        {"builtin.draw.procedural", "draw<procedural>"},
        {"builtin.frame.data", "storage_buffer<R5FrameData>"},
        {"builtin.frame.drawCount", "uint"},
        {"builtin.frame.viewIndex", "uint"},
        {"builtin.environment.cloud0", "texture2d<environment>"},
        {"builtin.environment.cloud1", "texture2d<environment>"},
        {"builtin.environment.sky0", "texture_cube<environment>"},
        {"builtin.environment.sky1", "texture_cube<environment>"},
        {"builtin.environment.rain", "texture2d<environment>"},
        {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
        {"builtin.scene.dynamicGeometries", "storage_buffer<R5GeometryRecord>"},
        {"builtin.scene.dynamicIndexData", "byte_address_buffer"},
        {"builtin.scene.dynamicVertexData", "byte_address_buffer"},
        {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
        {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
        {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
        {"builtin.scene.materialSamplers", "sampler_array<16>"},
        {"builtin.scene.materialTextures", "sampled_image_array"},
        {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
        {"builtin.scene.skins", "storage_buffer<R5SkinMatrix>"},
    };
    R5CompiledRenderGraph compiled;
    if (!expect(compile_r5_render_graph(description, builtins, compiled, diagnostics),
                "the typed gameplay ABI graph must dependency-compile") ||
        !expect(compiled.nodes.size() == 10U,
                "the validation outputs must keep every representative family live"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    std::vector<R5RenderGraphShaderContract> contracts;
    contracts.reserve(compiled.nodes.size());
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        if (!node.program)
            continue;
        contracts.emplace_back();
        if (!expect(build_r5_render_graph_shader_contract(
                        node, contracts.back(),
                        diagnostics),
                    "every programmed gameplay node must generate a shader contract"))
        {
            std::cerr << diagnostics << '\n';
            return false;
        }
    }
    if (!expect(link_r5_render_graph_shader_contracts(contracts, diagnostics),
                "the JSON gameplay nodes must link one shared physical ABI"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    R5RenderGraphShaderCompiler compiler(FilesystemShaderVfs::read, &root);
    std::vector<R5RenderGraphShaderArtifact> artifacts;
    std::size_t stage_count = 0U;
    std::size_t contract_index = 0;
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        if (!node.program)
            continue;
        artifacts.emplace_back();
        if (!expect(compiler.compile(node, contracts[contract_index++],
                                     artifacts.back(), diagnostics),
                    "every linked JSON gameplay shader must compile and reflect"))
        {
            std::cerr << diagnostics << '\n';
            return false;
        }
        stage_count += artifacts.back().stages.size();
    }
    if (!expect(stage_count == 17U,
                "the JSON matrix must compile one compute and eight graphics programs"))
    {
        return false;
    }

    R5RenderGraphLayoutPlan layout;
    if (!expect(build_r5_render_graph_layout_plan(contracts, artifacts, layout, diagnostics),
                "the reflected gameplay matrix must lower to set 0/1/2 layouts"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    const auto* rigid = artifact_for(artifacts, "gameplay_rigid");
    const auto* skinned = artifact_for(artifacts, "gameplay_skinned");
    const auto* cull = artifact_for(artifacts, "gameplay_cull");
    const auto* lighting = artifact_for(artifacts, "gameplay_lighting");
    const auto* sky = artifact_for(artifacts, "gameplay_sky");
    const auto* clouds = artifact_for(artifacts, "gameplay_clouds");
    const auto* rain = artifact_for(artifacts, "gameplay_rain_streaks");
    const auto* rain_composite = artifact_for(artifacts, "gameplay_rain_composite");
    const auto* fullscreen = artifact_for(artifacts, "gameplay_fullscreen");
    if (!expect(rigid && skinned && cull && lighting && sky && clouds && rain &&
                    rain_composite && fullscreen,
                "every representative artifact must be retained"))
    {
        return false;
    }
    const auto* rigid_vertex = stage_for(*rigid, R5ShaderStage::Vertex);
    const auto rigid_vertex_artifact = std::ranges::find(
        rigid->stages, R5ShaderStage::Vertex,
        &R5RenderGraphShaderStageArtifact::stage);
    if (!expect(rigid_vertex_artifact != rigid->stages.end() &&
                    !has_overaligned_load(
                        rigid_vertex_artifact->spirv, 4U),
            "physical geometry loads must retain conservative 4-byte alignment"))
    {
        return false;
    }
    if (!expect(has_dont_flatten_selection(
                    rigid_vertex_artifact->spirv),
            "static BDA and dynamic descriptor loads must remain in distinct control-flow branches"))
    {
        return false;
    }
    constexpr std::uint32_t BuiltInInstanceIndex = 43U;
    constexpr std::uint32_t BuiltInDrawIndex = 4426U;
    if (!expect(has_builtin(rigid_vertex_artifact->spirv,
                    BuiltInInstanceIndex) &&
                    !has_builtin(rigid_vertex_artifact->spirv,
                        BuiltInDrawIndex),
            "indirect geometry must index compacted draws through firstInstance"))
    {
        return false;
    }
    const auto* rigid_fragment = stage_for(*rigid, R5ShaderStage::Fragment);
    const auto* skinned_vertex = stage_for(*skinned, R5ShaderStage::Vertex);
    const auto* cull_compute = stage_for(*cull, R5ShaderStage::Compute);
    const auto* lighting_fragment = stage_for(*lighting, R5ShaderStage::Fragment);
    const auto* sky_fragment = stage_for(*sky, R5ShaderStage::Fragment);
    const auto* clouds_fragment = stage_for(*clouds, R5ShaderStage::Fragment);
    const auto* fullscreen_fragment = stage_for(*fullscreen, R5ShaderStage::Fragment);
    R5RenderGraphResourcePlan resources;
    if (!expect(build_r5_render_graph_resource_plan(
                    description, compiled, layout, resources, diagnostics),
                "the gameplay ABI must lower named images and buffers"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto indirect = std::ranges::find(resources.buffers,
        "gameplay_cull.indirectDraws",
        &R5RenderGraphBufferResourcePlan::source);
    const auto indirect_count = std::ranges::find(resources.buffers,
        "gameplay_cull.visibleDrawCount",
        &R5RenderGraphBufferResourcePlan::source);
    const auto depth = std::ranges::find(resources.images,
        "gameplay_rigid.depth", &R5RenderGraphImageResourcePlan::source);
    R5RenderGraphRenderingPlan rendering;
    if (!expect(build_r5_render_graph_rendering_plan(description, compiled,
                    resources, artifacts, rendering, diagnostics),
                "the gameplay ABI must lower compute and indirect graphics work"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    R5RenderGraphSynchronizationPlan synchronization;
    if (!expect(build_r5_render_graph_synchronization_plan(description,
                    compiled, resources, synchronization, diagnostics),
                "the gameplay ABI must lower image and buffer hazards"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto rain_node = std::ranges::find(rendering.nodes,
        "gameplay_rain_streaks", &R5RenderGraphGraphicsNodePlan::node_id);
    return expect(resources.images.size() == 19U &&
                      depth != resources.images.end() &&
                      depth->format == R5RenderGraphImageFormat::D32Float &&
                      (depth->usage & R5RenderGraphImageDepthAttachment) != 0,
                  "the gameplay graph must plan its G-buffer, lighting, and final images") &&
           expect(resources.buffers.size() == 13U,
                  "the gameplay graph must retain ten consumed builtins and three graph-local buffers") &&
           expect(indirect != resources.buffers.end() &&
                      indirect->element_size == 16U &&
                      (indirect->usage & R5RenderGraphBufferIndirect) != 0,
                  "the cull output must become a 16-byte indirect draw stream") &&
           expect(indirect_count != resources.buffers.end() &&
                      indirect_count->element_size == 4U &&
                      indirect_count->element_capacity == 1U &&
                      (indirect_count->usage &
                          R5RenderGraphBufferIndirect) != 0 &&
                      (indirect_count->usage &
                          R5RenderGraphBufferTransferDestination) != 0,
                  "the cull output must expose one clearable indirect count") &&
           expect(resources.buffer_descriptors.size() == 15U,
                  "all producer and consumer storage-buffer descriptors must be planned") &&
           expect(rendering.compute_nodes.size() == 1U &&
                      rendering.compute_nodes[0].node_id == "gameplay_cull" &&
                      rendering.nodes.size() == 9U &&
                      rendering.nodes[0].operation ==
                          R5RenderGraphGraphicsOperation::DrawIndirect &&
                      rendering.nodes[0].work_source ==
                          "gameplay_cull.indirectDraws" &&
                      rendering.nodes[0].work_count_source ==
                          "gameplay_cull.visibleDrawCount" &&
                      rendering.nodes[0].depth_test_enable &&
                      rendering.nodes[0].depth_write_enable &&
                      rendering.nodes[0].depth_attachment &&
                      rendering.nodes[0].depth_attachment->format ==
                          R5RenderGraphImageFormat::D32Float,
                  "the gameplay plan must retain its compute dispatch and indirect stream") &&
           expect(rain_node != rendering.nodes.end() &&
                      rain_node->operation ==
                          R5RenderGraphGraphicsOperation::DrawProcedural &&
                      rain_node->vertex_count == 15000U &&
                      rain_node->blend_enable,
                  "rain must lower to one blended JSON-sized procedural draw") &&
           expect(synchronization.nodes.size() == 10U &&
                      synchronization.nodes[0].buffer_barriers.size() == 6U &&
                      synchronization.nodes[1].buffer_barriers.size() == 10U,
                  "the gameplay plan must synchronize host scene uploads, compute writes, and indirect reads") &&
           expect(rigid_vertex && rigid_vertex->descriptors.size() == 7U,
                  "rigid pulling must retain frame, metadata, and dynamic geometry buffers") &&
           expect(skinned_vertex && skinned_vertex->descriptors.size() == 5U,
                  "skinned pulling must add only the palette table") &&
           expect(rigid_fragment && rigid_fragment->descriptors.size() == 3U &&
                      descriptor_matches(*rigid_fragment, "materialTextures", 1U, 0U) &&
                      descriptor_matches(*rigid_fragment, "materialSamplers", 1U, 16U),
                  "materials must use an unbounded image table and bounded sampler table") &&
           expect(cull_compute && cull_compute->descriptors.size() == 6U &&
                      cull_compute->push_constants.size() == 1U,
                  "culling must retain shared inputs, graph outputs, and small execution constants") &&
           expect(lighting_fragment && lighting_fragment->descriptors.size() == 6U &&
                      descriptor_matches(*lighting_fragment, "lights", 0U, 1U),
                  "environment and local lighting must retain frame, G-buffer, depth, and light inputs") &&
           expect(sky_fragment && sky_fragment->descriptors.size() == 6U &&
                      descriptor_matches(*sky_fragment, "sky0", 0U, 1U) &&
                      descriptor_matches(*sky_fragment, "sky1", 0U, 1U) &&
                      descriptor_matches(*sky_fragment, "materialSamplers", 1U, 16U),
                  "sky rendering must retain frame, depth, lighting, cubemaps, and samplers") &&
           expect(clouds_fragment && clouds_fragment->descriptors.size() == 6U &&
                      descriptor_matches(*clouds_fragment, "cloud0", 0U, 1U) &&
                      descriptor_matches(*clouds_fragment, "cloud1", 0U, 1U) &&
                      descriptor_matches(*clouds_fragment, "materialSamplers", 1U, 16U),
                  "cloud rendering must retain frame, depth, sky, weather textures, and samplers") &&
           expect(fullscreen_fragment && fullscreen_fragment->descriptors.size() == 3U &&
                      descriptor_matches(*fullscreen_fragment, "frameData", 0U, 1U) &&
                      descriptor_matches(*fullscreen_fragment, "sceneColor", 2U, 1U) &&
                      descriptor_matches(*fullscreen_fragment, "uiColor", 2U, 1U),
                  "fullscreen output must expose frame display settings, scene color, and UI") &&
           expect(layout.shared_sets.size() == 2U &&
                      layout.shared_sets[0].descriptor_set == 0U &&
                      layout.shared_sets[1].descriptor_set == 1U,
                  "the matrix must lower the versioned shared ABI to set zero and one");
}

bool shader_reload_recompiles_changed_shared_includes()
{
    MemoryShaderVfs vfs;
    vfs.files = {
        {"graphs/reload.json", R"json({
            "name": "include_reload",
            "nodeFiles": ["nodes/reload.json"],
            "outputs": {"frame": {"source": "reload.frame", "type": "image2d<present_color>"}}
        })json"},
        {"nodes/reload.json", R"json({
            "id": "reload",
            "kind": "graphics",
            "program": {
                "vertex": {"source": "r5/tests/include_reload.hlsl", "entry": "vs_main"},
                "fragment": {"source": "r5/tests/include_reload.hlsl", "entry": "ps_main"}
            },
            "outputs": {
                "frame": {
                    "type": "image2d<present_color>",
                    "extent": "swapchain",
                    "lifetime": "external",
                    "binding": {"class": "color_attachment", "visibility": ["fragment"],
                                "location": 0, "load": "discard", "store": "store"}
                }
            },
            "pipeline": {"topology": "triangle_list", "cull": "none",
                         "depthTest": "disabled", "depthWrite": false, "blend": false}
        })json"},
        {"r5/tests/include_reload.hlsl", R"hlsl(
#include "common/include_reload_color.hlsl"
struct VertexOutput { float4 position : SV_Position; };
VertexOutput vs_main(uint vertex : SV_VertexID)
{
    VertexOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}
struct FragmentOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};
FragmentOutput ps_main()
{
    FragmentOutput output;
    output.frame = XRAY_R5_RELOAD_COLOR;
    return output;
}
)hlsl"},
        {"r5/common/include_reload_color.hlsl",
         "#define XRAY_R5_RELOAD_COLOR float4(0.1, 0.2, 0.3, 1.0)\n"},
    };

    R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs);
    R5RenderGraphRuntime runtime(MemoryShaderVfs::read, &vfs, {}, &compiler);
    std::string diagnostics;
    if (!expect(runtime.stage_reload("graphs/reload.json", diagnostics),
                "the include-reload graph must stage") ||
        !expect(runtime.publish_pending_at_frame_boundary(),
                "the include-reload graph must publish"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto previous_spirv = runtime.active()->shader_artifacts[0].stages[1].spirv;
    vfs.files["r5/common/include_reload_color.hlsl"] =
        "#define XRAY_R5_RELOAD_COLOR float4(0.8, 0.2, 0.1, 1.0)\n";
    vfs.requests.clear();

    if (!expect(runtime.stage_shader_reload(diagnostics),
                "shader-only reload must recompile a changed shared include") ||
        !expect(std::ranges::none_of(vfs.requests, [](const std::string& path) {
                    return path.ends_with(".json");
                }),
                "shader-only include reload must not reread graph JSON") ||
        !expect(std::ranges::find(vfs.requests, "r5/common/include_reload_color.hlsl") !=
                    vfs.requests.end(),
                "the active shader compile must reread its shared include") ||
        !expect(runtime.pending()->shader_artifacts[0].stages[1].spirv != previous_spirv,
                "the changed include must produce replacement fragment SPIR-V") ||
        !expect(runtime.publish_pending_at_frame_boundary(),
                "the ABI-compatible include candidate must publish") ||
        !expect(runtime.active()->generation == 2U,
                "include publication must advance the active generation"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    return true;
}

bool stages_the_runtime_gameplay_graph_end_to_end()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphShaderCompiler compiler(FilesystemShaderVfs::read, &root);
    const std::vector<R5RenderGraphBuiltin> builtins = {
        {"builtin.draw_stream.ui", "draw_stream<ui>"},
        {"builtin.draw.procedural", "draw<procedural>"},
        {"builtin.frame.data", "storage_buffer<R5FrameData>"},
        {"builtin.frame.drawCount", "uint"},
        {"builtin.frame.viewIndex", "uint"},
        {"builtin.environment.cloud0", "texture2d<environment>"},
        {"builtin.environment.cloud1", "texture2d<environment>"},
        {"builtin.environment.sky0", "texture_cube<environment>"},
        {"builtin.environment.sky1", "texture_cube<environment>"},
        {"builtin.environment.rain", "texture2d<environment>"},
        {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
        {"builtin.scene.dynamicGeometries", "storage_buffer<R5GeometryRecord>"},
        {"builtin.scene.dynamicIndexData", "byte_address_buffer"},
        {"builtin.scene.dynamicVertexData", "byte_address_buffer"},
        {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
        {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
        {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
        {"builtin.scene.materialSamplers", "sampler_array<16>"},
        {"builtin.scene.materialTextures", "sampled_image_array"},
        {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
    };
    R5RenderGraphRuntime runtime(
        FilesystemShaderVfs::read, &root, builtins, &compiler);
    std::string diagnostics;
    if (!expect(runtime.stage_reload("r5/rendergraphs/gameplay.json",
                    diagnostics),
                "the runtime gameplay graph must stage end to end"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto* pending = runtime.pending();
    const bool has_clouds = pending && std::ranges::any_of(
        pending->compiled.nodes, [pending](const auto& compiled_node) {
            return pending->description.nodes[compiled_node.description_index].id ==
                "gameplay_clouds";
        });
    const bool has_cloud0 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.cloud0" &&
                image.format == R5RenderGraphImageFormat::ExternalSampled;
        });
    const bool has_cloud1 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.cloud1" &&
                image.format == R5RenderGraphImageFormat::ExternalSampled;
        });
    const bool has_sky = pending && std::ranges::any_of(
        pending->compiled.nodes, [pending](const auto& compiled_node) {
            return pending->description.nodes[compiled_node.description_index].id ==
                "gameplay_sky";
        });
    const bool has_sky0 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.sky0" &&
                image.lifetime == R5RenderGraphImageLifetime::External;
        });
    const bool has_sky1 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.sky1" &&
                image.lifetime == R5RenderGraphImageLifetime::External;
        });
    const bool has_rain = pending && std::ranges::any_of(
        pending->compiled.nodes, [pending](const auto& compiled_node) {
            return pending->description.nodes[compiled_node.description_index].id ==
                "gameplay_rain_streaks";
        });
    const bool has_rain_image = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.rain" &&
                image.format == R5RenderGraphImageFormat::ExternalSampled;
        });
    return expect(pending && pending->compiled.nodes.size() == 9U &&
                      has_clouds && has_cloud0 && has_cloud1 &&
                      has_sky && has_sky0 && has_sky1 && has_rain &&
                      has_rain_image &&
                      pending->resource_plan && pending->layout_plan &&
                      pending->synchronization_plan &&
                      pending->rendering_plan &&
                      pending->rendering_plan->compute_nodes.size() == 1U &&
                      pending->rendering_plan->nodes.size() == 8U,
        "the runtime gameplay candidate must retain sky, clouds, and rain passes");
}
} // namespace

int main()
{
    const bool passed = compiles_json_driven_gameplay_abi_matrix() &&
                        stages_the_runtime_gameplay_graph_end_to_end() &&
                        shader_reload_recompiles_changed_shared_includes();
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
