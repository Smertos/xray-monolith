#include "R5RenderGraphShaderContract.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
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
                "engine resources must use set zero") ||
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
    node.inputs[0].binding.reset();
    return expect(!build_r5_render_graph_shader_contract(node, contract, diagnostics),
                  "shader dependencies without binding contracts must be rejected") &&
           expect(diagnostics.find("has no binding contract") != std::string::npos,
                  "missing-binding diagnostics must name the incomplete contract");
}
} // namespace

int main()
{
    const bool passed = generates_a_deterministic_physical_shader_abi() &&
                        validates_structural_spirv_against_json() &&
                        validates_push_constant_members_and_visibility() &&
                        rejects_ambiguous_contracts_transactionally();
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
