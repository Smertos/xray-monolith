#include "R5RenderGraph.h"
#include "R5RenderGraphLayout.h"
#include "R5RenderGraphShaderCompiler.h"
#include "R5RenderGraphShaderContract.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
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
        {"builtin.frame.data", "storage_buffer<R5FrameData>"},
        {"builtin.frame.drawCount", "uint"},
        {"builtin.frame.viewIndex", "uint"},
        {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
        {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
        {"builtin.scene.indexData", "byte_address_buffer"},
        {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
        {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
        {"builtin.scene.materialSamplers", "sampler_array<16>"},
        {"builtin.scene.materialTextures", "sampled_image_array"},
        {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
        {"builtin.scene.skins", "storage_buffer<R5SkinMatrix>"},
        {"builtin.scene.vertexData", "byte_address_buffer"},
    };
    R5CompiledRenderGraph compiled;
    if (!expect(compile_r5_render_graph(description, builtins, compiled, diagnostics),
                "the typed gameplay ABI graph must dependency-compile") ||
        !expect(compiled.nodes.size() == 5U,
                "the validation outputs must keep every representative family live"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    std::vector<R5RenderGraphShaderContract> contracts;
    contracts.reserve(compiled.nodes.size());
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        contracts.emplace_back();
        if (!expect(build_r5_render_graph_shader_contract(
                        description.nodes[compiled_node.description_index], contracts.back(),
                        diagnostics),
                    "every JSON gameplay node must generate a shader contract"))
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
    for (std::size_t index = 0; index != compiled.nodes.size(); ++index)
    {
        artifacts.emplace_back();
        if (!expect(compiler.compile(description.nodes[compiled.nodes[index].description_index],
                                     contracts[index], artifacts.back(), diagnostics),
                    "every linked JSON gameplay shader must compile and reflect"))
        {
            std::cerr << diagnostics << '\n';
            return false;
        }
        stage_count += artifacts.back().stages.size();
    }
    if (!expect(stage_count == 9U,
                "the JSON matrix must compile one compute and four graphics programs"))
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
    const auto* fullscreen = artifact_for(artifacts, "gameplay_fullscreen");
    if (!expect(rigid && skinned && cull && lighting && fullscreen,
                "every representative artifact must be retained"))
    {
        return false;
    }
    const auto* rigid_vertex = stage_for(*rigid, R5ShaderStage::Vertex);
    const auto* rigid_fragment = stage_for(*rigid, R5ShaderStage::Fragment);
    const auto* skinned_vertex = stage_for(*skinned, R5ShaderStage::Vertex);
    const auto* cull_compute = stage_for(*cull, R5ShaderStage::Compute);
    const auto* lighting_fragment = stage_for(*lighting, R5ShaderStage::Fragment);
    const auto* fullscreen_fragment = stage_for(*fullscreen, R5ShaderStage::Fragment);
    return expect(rigid_vertex && rigid_vertex->descriptors.size() == 6U,
                  "rigid pulling must retain frame, geometry, instance, draw, index, and vertex buffers") &&
           expect(skinned_vertex && skinned_vertex->descriptors.size() == 7U,
                  "skinned pulling must add only the palette table") &&
           expect(rigid_fragment && rigid_fragment->descriptors.size() == 3U &&
                      descriptor_matches(*rigid_fragment, "materialTextures", 1U, 0U) &&
                      descriptor_matches(*rigid_fragment, "materialSamplers", 1U, 16U),
                  "materials must use an unbounded image table and bounded sampler table") &&
           expect(cull_compute && cull_compute->descriptors.size() == 5U &&
                      cull_compute->push_constants.size() == 1U,
                  "culling must retain shared inputs, graph outputs, and small execution constants") &&
           expect(lighting_fragment && lighting_fragment->descriptors.size() == 5U,
                  "deferred lighting must retain frame, light, and three G-buffer inputs") &&
           expect(fullscreen_fragment && fullscreen_fragment->descriptors.size() == 1U &&
                      fullscreen_fragment->descriptors[0].descriptor_set == 2U,
                  "fullscreen copy must expose only its graph-local scene input") &&
           expect(layout.shared_sets.size() == 2U &&
                      layout.shared_sets[0].descriptor_set == 0U &&
                      layout.shared_sets[1].descriptor_set == 1U,
                  "the matrix must lower the versioned shared ABI to set zero and one");
}
} // namespace

int main()
{
    return compiles_json_driven_gameplay_abi_matrix() ? EXIT_SUCCESS : EXIT_FAILURE;
}
