#include "R5RenderGraphShaderContract.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace r5_render_graph_shader_contract_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

R5RenderGraphBinding binding(std::string resource_class, std::vector<std::string> visibility = {})
{
    R5RenderGraphBinding result;
    result.resource_class = std::move(resource_class);
    result.visibility = std::move(visibility);
    return result;
}

R5RenderGraphInput input(std::string name, std::string source, R5RenderGraphBinding resource)
{
    R5RenderGraphInput result;
    result.name = std::move(name);
    result.source = std::move(source);
    result.type = "test";
    result.binding = std::move(resource);
    return result;
}

R5RenderGraphNode graphics_node()
{
    R5RenderGraphNode node;
    node.id = "gbuffer";
    node.kind = R5RenderGraphNodeKind::Graphics;
    R5RenderGraphProgram program;
    program.vertex = R5RenderGraphProgramStage{"gbuffer.hlsl", "vs_main"};
    program.fragment = R5RenderGraphProgramStage{"gbuffer.hlsl", "ps_main"};
    node.program = std::move(program);
    node.inputs = {
        input("scene", "lighting.color", binding("sampled_image", {"fragment"})),
        input("materials", "builtin.bindless.images", binding("sampled_image_array", {"fragment"})),
        input("vertices", "builtin.geometry.vertices", binding("storage_buffer", {"vertex"})),
    };
    R5RenderGraphOutput color;
    color.name = "color";
    color.type = "image2d<scene_color>";
    color.binding = binding("color_attachment");
    color.binding->location = 0U;
    node.outputs.push_back(std::move(color));
    return node;
}

R5SpirvDescriptor descriptor(std::string name, std::uint32_t descriptor_set,
                             std::uint32_t binding_index, R5SpirvDescriptorKind kind,
                             std::uint32_t array_count = 1U)
{
    R5SpirvDescriptor result;
    result.name = std::move(name);
    result.descriptor_set = descriptor_set;
    result.binding = binding_index;
    result.kind = kind;
    result.array_count = array_count;
    return result;
}

std::vector<R5SpirvMetadata> compatible_graphics_metadata()
{
    R5SpirvMetadata vertex;
    vertex.stage = R5ShaderStage::Vertex;
    vertex.entry_point = "vs_main";
    vertex.descriptors.push_back(
        descriptor("vertices", 0U, 0U, R5SpirvDescriptorKind::StorageBuffer));

    R5SpirvMetadata fragment;
    fragment.stage = R5ShaderStage::Fragment;
    fragment.entry_point = "ps_main";
    fragment.descriptors = {
        descriptor("materials", 1U, 0U, R5SpirvDescriptorKind::SampledImage, 0U),
        descriptor("scene", 2U, 0U, R5SpirvDescriptorKind::SampledImage),
    };
    fragment.interface_variables.push_back({"color", R5SpirvStorageClass::Output, 0U, 0U});
    return {std::move(vertex), std::move(fragment)};
}

bool generates_a_deterministic_physical_shader_abi()
{
    R5RenderGraphNode node = graphics_node();
    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!expect(build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "a typed graphics node must produce a shader contract"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    if (!expect(contract.stages.size() == 2U && contract.stages[0].stage == R5ShaderStage::Vertex &&
                    contract.stages[1].stage == R5ShaderStage::Fragment,
                "the contract must preserve declared stages and entry points") ||
        !expect(contract.bindings.size() == 3U,
                "every shader-visible JSON resource must receive a physical binding") ||
        !expect(contract.bindings[0].resource_name == "vertices" &&
                    contract.bindings[0].descriptor_set == 0U && contract.bindings[0].binding == 0U,
                "scene-view buffers must use the frame-local set") ||
        !expect(contract.bindings[1].resource_name == "materials" &&
                    contract.bindings[1].descriptor_set == 1U &&
                    contract.bindings[1].binding == 0U && contract.bindings[1].array_count == 0U,
                "bindless arrays must use set one and unbounded cardinality") ||
        !expect(contract.bindings[2].resource_name == "scene" &&
                    contract.bindings[2].descriptor_set == 2U && contract.bindings[2].binding == 0U,
                "graph-produced resources must use set two") ||
        !expect(contract.color_outputs.size() == 1U && contract.color_outputs[0].name == "color" &&
                    contract.color_outputs[0].location == 0U,
                "fragment attachment semantics must retain their location") ||
        !expect(contract.generated_hlsl.find(
                    "#define XRAY_R5_BINDING_materials [[vk::binding(0, 1)]]") != std::string::npos,
                "generated HLSL must publish the bindless physical binding") ||
        !expect(contract.generated_hlsl.find(
                    "#define XRAY_R5_COLOR_OUTPUT_color [[vk::location(0)]]") != std::string::npos,
                "generated HLSL must publish the attachment location"))
    {
        return false;
    }

    std::reverse(node.inputs.begin(), node.inputs.end());
    R5RenderGraphShaderContract reordered;
    return expect(build_r5_render_graph_shader_contract(node, reordered, diagnostics),
                  "reordered JSON resources must still generate") &&
           expect(reordered.generated_hlsl == contract.generated_hlsl,
                  "physical assignment must not depend on JSON object order");
}

bool validates_structural_spirv_against_json()
{
    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!build_r5_render_graph_shader_contract(graphics_node(), contract, diagnostics))
        return expect(false, "the shared graphics contract must build");

    std::vector<R5SpirvMetadata> metadata = compatible_graphics_metadata();
    if (!expect(validate_r5_render_graph_shader_contract(contract, metadata, diagnostics),
                "matching structural SPIR-V metadata must validate"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    metadata[1].descriptors[0].name = "wrong_materials";
    if (!expect(!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics),
                "HLSL resource-name drift must be rejected") ||
        !expect(diagnostics.find("does not match") != std::string::npos,
                "descriptor mismatch diagnostics must identify structural drift"))
    {
        return false;
    }

    metadata = compatible_graphics_metadata();
    metadata[0].descriptors.clear();
    if (!expect(!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics),
                "missing stage-visible resources must be rejected") ||
        !expect(diagnostics.find("missing descriptor 'vertices'") != std::string::npos,
                "missing-resource diagnostics must name the JSON resource"))
    {
        return false;
    }

    metadata = compatible_graphics_metadata();
    metadata[1].descriptors.push_back(
        descriptor("undeclared", 2U, 7U, R5SpirvDescriptorKind::SampledImage));
    if (!expect(!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics),
                "undeclared reflected descriptors must be rejected") ||
        !expect(diagnostics.find("undeclared descriptor") != std::string::npos,
                "unexpected-resource diagnostics must identify the policy violation"))
    {
        return false;
    }

    metadata = compatible_graphics_metadata();
    metadata[0].entry_point = "wrong_entry";
    if (!expect(!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics),
                "entry-point drift must be rejected") ||
        !expect(diagnostics.find("entry point mismatch") != std::string::npos,
                "entry-point diagnostics must explain the reflected mismatch"))
    {
        return false;
    }

    metadata = compatible_graphics_metadata();
    metadata[1].interface_variables[0].location = 1U;
    return expect(!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics),
                  "fragment attachment location drift must be rejected") &&
           expect(diagnostics.find("color output 'color'") != std::string::npos,
                  "attachment diagnostics must name the JSON output");
}

bool validates_push_constant_members_and_visibility()
{
    R5RenderGraphNode node;
    node.id = "cull";
    node.kind = R5RenderGraphNodeKind::Compute;
    R5RenderGraphProgram program;
    program.compute = R5RenderGraphProgramStage{"cull.hlsl", "main"};
    node.program = std::move(program);
    node.inputs.push_back(
        input("instances", "builtin.scene.instances", binding("storage_buffer", {"compute"})));
    R5RenderGraphPushConstants push;
    push.type = "CullConstants";
    push.visibility = {"compute"};
    push.values = {
        {"viewIndex", "builtin.frame.viewIndex", "uint"},
        {"frameNumber", "builtin.frame.number", "uint"},
    };
    node.push_constants = std::move(push);

    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!expect(build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "compute push constants must generate") ||
        !expect(contract.generated_hlsl.find("XRAY_R5_PUSH_CONSTANT") != std::string::npos,
                "the generated header must expose the push-constant attribute"))
    {
        return false;
    }

    R5SpirvMetadata metadata;
    metadata.stage = R5ShaderStage::Compute;
    metadata.entry_point = "main";
    metadata.descriptors.push_back(
        descriptor("instances", 0U, 0U, R5SpirvDescriptorKind::StorageBuffer));
    R5SpirvPushConstantRange range;
    range.members = {{"viewIndex", 0U, 4U}, {"frameNumber", 4U, 4U}};
    metadata.push_constants.push_back(std::move(range));
    if (!expect(validate_r5_render_graph_shader_contract(
                    contract, std::span<const R5SpirvMetadata>{&metadata, 1}, diagnostics),
                "matching push-constant members must validate"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    metadata.push_constants[0].members[1].name = "wrongMember";
    return expect(!validate_r5_render_graph_shader_contract(
                      contract, std::span<const R5SpirvMetadata>{&metadata, 1}, diagnostics),
                  "push-constant member drift must be rejected") &&
           expect(diagnostics.find("push-constant member mismatch") != std::string::npos,
                  "push-constant diagnostics must identify member drift");
}

bool rejects_ambiguous_contracts_transactionally()
{
    R5RenderGraphShaderContract contract;
    contract.node_id = "unchanged";
    std::string diagnostics;
    R5RenderGraphNode node = graphics_node();
    node.inputs[0].binding->resource_class = "unknown_descriptor";
    if (!expect(!build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "unknown descriptor classes must be rejected") ||
        !expect(diagnostics.find("unknown_descriptor") != std::string::npos,
                "descriptor-class diagnostics must retain the JSON value") ||
        !expect(contract.node_id == "unchanged",
                "failed generation must preserve the caller's prior contract"))
    {
        return false;
    }

    node = graphics_node();
    node.inputs[0].binding->visibility = {"compute"};
    if (!expect(!build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "visibility outside the node program must be rejected") ||
        !expect(diagnostics.find("not in the node program") != std::string::npos,
                "visibility diagnostics must explain the stage mismatch"))
    {
        return false;
    }

    node = graphics_node();
    node.inputs[0].name = "invalid-name";
    if (!expect(!build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "non-HLSL resource identifiers must be rejected") ||
        !expect(diagnostics.find("valid HLSL identifier") != std::string::npos,
                "identifier diagnostics must explain the authoring contract"))
    {
        return false;
    }

    node = graphics_node();
    node.inputs[0].binding->resource_class = "sampled_image_array";
    if (!expect(!build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "graph-local variable descriptor arrays must be rejected") ||
        !expect(diagnostics.find("graph-local unbounded") != std::string::npos,
                "variable-array diagnostics must explain the shared-table requirement"))
    {
        return false;
    }

    node = graphics_node();
    node.inputs[0].binding.reset();
    return expect(!build_r5_render_graph_shader_contract(node, contract, diagnostics),
                  "shader dependencies without binding contracts must be rejected") &&
           expect(diagnostics.find("has no binding contract") != std::string::npos,
                  "missing-binding diagnostics must name the incomplete contract");
}

R5RenderGraphNode shared_binding_node(std::string id, std::string resource_name,
                                      std::string semantic, std::string resource_class)
{
    R5RenderGraphNode node;
    node.id = std::move(id);
    node.kind = R5RenderGraphNodeKind::Compute;
    R5RenderGraphProgram program;
    program.compute = R5RenderGraphProgramStage{"shared.hlsl", "main"};
    node.program = std::move(program);
    node.inputs.push_back(input(std::move(resource_name), std::move(semantic),
                                binding(std::move(resource_class), {"compute"})));
    return node;
}

const R5RenderGraphShaderBindingContract* find_binding(
    const R5RenderGraphShaderContract& contract, std::string_view name)
{
    const auto found = std::ranges::find_if(contract.bindings, [&](const auto& candidate) {
        return candidate.resource_name == name;
    });
    return found == contract.bindings.end() ? nullptr : &*found;
}

bool links_shared_bindings_graph_wide_transactionally()
{
    R5RenderGraphNode first = shared_binding_node(
        "first", "z_frame", "builtin.frame.constants", "storage_buffer");
    R5RenderGraphNode second = shared_binding_node(
        "second", "a_scene", "builtin.scene.constants", "storage_buffer");
    second.inputs.push_back(input("frame_alias", "builtin.frame.constants",
                                  binding("storage_buffer", {"compute"})));

    std::vector<R5RenderGraphShaderContract> contracts(2);
    std::string diagnostics;
    if (!build_r5_render_graph_shader_contract(first, contracts[0], diagnostics) ||
        !build_r5_render_graph_shader_contract(second, contracts[1], diagnostics) ||
        !expect(link_r5_render_graph_shader_contracts(contracts, diagnostics),
                "compatible shared semantics must link across the graph"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    const auto* first_frame = find_binding(contracts[0], "z_frame");
    const auto* second_frame = find_binding(contracts[1], "frame_alias");
    const auto* second_scene = find_binding(contracts[1], "a_scene");
    if (!expect(first_frame && second_frame && second_scene,
                "linked contracts must retain every local HLSL resource") ||
        !expect(first_frame->binding == 0U && second_frame->binding == 0U,
                "aliases of one builtin semantic must share one physical binding") ||
        !expect(second_scene->descriptor_set == 0U && second_scene->binding == 1U,
                "scene-view bindings must coexist deterministically with frame bindings") ||
        !expect(contracts[1].generated_hlsl.find(
                    "XRAY_R5_BINDING_frame_alias [[vk::binding(0, 0)]]") != std::string::npos,
                "linking must regenerate each node's HLSL binding macros"))
    {
        return false;
    }

    auto reversed = contracts;
    std::ranges::reverse(reversed);
    if (!expect(link_r5_render_graph_shader_contracts(reversed, diagnostics),
                "reordered graph contracts must relink") ||
        !expect(find_binding(reversed[0], "frame_alias")->binding == 0U &&
                    find_binding(reversed[0], "a_scene")->binding == 1U &&
                    find_binding(reversed[1], "z_frame")->binding == 0U,
                "shared assignment must not depend on node order"))
    {
        return false;
    }

    R5RenderGraphShaderContract conflicting;
    if (!build_r5_render_graph_shader_contract(
            shared_binding_node("conflict", "frame", "builtin.frame.constants",
                                "uniform_buffer"),
            conflicting, diagnostics))
    {
        return expect(false, "the conflicting local contract must build before graph linking");
    }
    contracts.push_back(std::move(conflicting));
    const auto prior = contracts;
    return expect(!link_r5_render_graph_shader_contracts(contracts, diagnostics),
                  "one shared semantic cannot change descriptor kind between nodes") &&
           expect(diagnostics.find("builtin.frame.constants") != std::string::npos,
                  "shared ABI diagnostics must name the conflicting semantic") &&
           expect(contracts == prior,
                  "failed graph linking must preserve every prior contract");
}

bool in_place_color_inputs_become_blended_outputs()
{
    R5RenderGraphNode node = graphics_node();
    node.outputs.clear();
    node.inputs.push_back(input("target", "lighting.composite", binding("color_attachment")));
    node.inputs.back().access = "read_write";
    node.inputs.back().binding->location = 0U;
    node.pipeline.emplace();
    node.pipeline->blend = true;
    node.pipeline->blend_mode = "dual_source";
    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!expect(build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "an in-place color attachment must produce a shader contract") ||
        !expect(contract.color_outputs.size() == 1U &&
                    contract.color_outputs[0].name == "target" && contract.bindings.size() == 3U,
                "an in-place color attachment is an output, not a descriptor") ||
        !expect(contract.generated_hlsl.find(
                    "#define XRAY_R5_COLOR_OUTPUT_target [[vk::location(0)]]") !=
                        std::string::npos &&
                    contract.generated_hlsl.find("#define XRAY_R5_DESTINATION_FACTOR_target "
                                                 "[[vk::location(0), vk::index(1)]]") !=
                        std::string::npos,
                "dual-source blending must publish both fragment outputs"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    std::vector<R5SpirvMetadata> metadata = compatible_graphics_metadata();
    metadata[1].interface_variables.push_back(
        {"factor", R5SpirvStorageClass::Output, 0U, 0U, 1U});
    if (!expect(validate_r5_render_graph_shader_contract(contract, metadata, diagnostics),
                "matching dual-source outputs must validate"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    metadata[1].interface_variables.back() = {"other", R5SpirvStorageClass::Output, 1U, 0U};
    if (!expect(!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics) &&
                    diagnostics.find("destination factor") != std::string::npos,
                "a shader without the destination factor must be rejected"))
    {
        return false;
    }

    node.inputs.push_back(input("second", "lighting.mask", binding("color_attachment")));
    node.inputs.back().binding->location = 1U;
    return expect(!build_r5_render_graph_shader_contract(node, contract, diagnostics) &&
                      diagnostics.find("exactly one color attachment") != std::string::npos,
                  "dual-source blending supports a single attachment");
}
} // namespace r5_render_graph_shader_contract_tests

int R5RenderGraphShaderContractTests(int, char**)
{
    using namespace r5_render_graph_shader_contract_tests;

    const bool passed = generates_a_deterministic_physical_shader_abi() &&
                        validates_structural_spirv_against_json() &&
                        validates_push_constant_members_and_visibility() &&
                        rejects_ambiguous_contracts_transactionally() &&
                        in_place_color_inputs_become_blended_outputs() &&
                        links_shared_bindings_graph_wide_transactionally();
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
