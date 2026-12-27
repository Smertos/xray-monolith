#include "R5RenderGraphLayout.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace r5_render_graph_layout_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

R5RenderGraphShaderBindingContract shader_binding(
    std::string name, std::string semantic, std::uint32_t descriptor_set,
    R5SpirvDescriptorKind kind, std::uint32_t count, R5ShaderStage stage)
{
    R5RenderGraphShaderBindingContract result;
    result.resource_name = std::move(name);
    result.semantic_source = std::move(semantic);
    result.descriptor_set = descriptor_set;
    result.kind = kind;
    result.array_count = count;
    result.stages = r5_shader_stage_bit(stage);
    return result;
}

R5RenderGraphShaderContract contract(std::string id, R5ShaderStage stage)
{
    R5RenderGraphShaderContract result;
    result.node_id = std::move(id);
    result.stages.push_back({stage, "main"});
    result.bindings = {
        shader_binding(stage == R5ShaderStage::Compute ? "frame" : "frame_alias",
                       "builtin.frame.constants", 0U,
                       R5SpirvDescriptorKind::UniformBuffer, 1U, stage),
        shader_binding(stage == R5ShaderStage::Compute ? "images" : "image_alias",
                       "builtin.bindless.sampledImages", 1U,
                       R5SpirvDescriptorKind::SampledImage, 0U, stage),
    };
    if (stage == R5ShaderStage::Compute)
    {
        result.bindings.push_back(shader_binding(
            "draws", "compute.draws", 2U, R5SpirvDescriptorKind::StorageBuffer, 1U, stage));
        result.push_constant_members = {"frameIndex"};
        result.push_constant_stages = r5_shader_stage_bit(stage);
    }
    return result;
}

R5SpirvDescriptor reflected_descriptor(const R5RenderGraphShaderBindingContract& binding)
{
    R5SpirvDescriptor result;
    result.name = binding.resource_name;
    result.descriptor_set = binding.descriptor_set;
    result.binding = binding.binding;
    result.kind = binding.kind;
    result.array_count = binding.array_count;
    if (binding.kind == R5SpirvDescriptorKind::UniformBuffer ||
        binding.kind == R5SpirvDescriptorKind::StorageBuffer)
    {
        result.block_size = 16U;
        result.members.push_back({"value", 0U, 16U});
    }
    return result;
}

R5RenderGraphShaderArtifact artifact(const R5RenderGraphShaderContract& contract)
{
    R5RenderGraphShaderArtifact result;
    result.node_id = contract.node_id;
    R5RenderGraphShaderStageArtifact stage;
    stage.stage = contract.stages[0].stage;
    stage.entry_point = "main";
    stage.source_identity = "test.hlsl";
    stage.metadata.stage = stage.stage;
    stage.metadata.entry_point = stage.entry_point;
    for (const auto& binding : contract.bindings)
        stage.metadata.descriptors.push_back(reflected_descriptor(binding));
    if (!contract.push_constant_members.empty())
    {
        R5SpirvPushConstantRange range;
        range.offset = 0U;
        range.size = 4U;
        range.members.push_back({"frameIndex", 0U, 4U});
        stage.metadata.push_constants.push_back(std::move(range));
    }
    result.stages.push_back(std::move(stage));
    return result;
}

bool lowers_shared_and_local_layouts()
{
    std::vector<R5RenderGraphShaderContract> contracts = {
        contract("compute", R5ShaderStage::Compute),
        contract("fragment", R5ShaderStage::Fragment),
    };
    std::string diagnostics;
    if (!expect(link_r5_render_graph_shader_contracts(contracts, diagnostics),
                "the test contracts must link before layout lowering"))
        return false;
    const std::vector<R5RenderGraphShaderArtifact> artifacts = {
        artifact(contracts[0]), artifact(contracts[1])};

    R5RenderGraphLayoutPlan plan;
    if (!expect(build_r5_render_graph_layout_plan(contracts, artifacts, plan, diagnostics),
                "validated graph shaders must lower into a layout plan"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const R5ShaderStageMask shared_stages =
        r5_shader_stage_bit(R5ShaderStage::Compute) |
        r5_shader_stage_bit(R5ShaderStage::Fragment);
    return expect(plan.shared_sets.size() == 2U &&
                      plan.shared_sets[0].descriptor_set == 0U &&
                      plan.shared_sets[1].descriptor_set == 1U,
                  "the plan must always retain shared set zero and one") &&
           expect(plan.shared_sets[0].bindings.size() == 1U &&
                      plan.shared_sets[0].bindings[0].semantic_source ==
                          "builtin.frame.constants" &&
                      plan.shared_sets[0].bindings[0].stages == shared_stages,
                  "shared engine bindings must merge visibility across nodes") &&
           expect(plan.shared_sets[1].update_after_bind &&
                      plan.shared_sets[1].bindings.size() == 1U &&
                      plan.shared_sets[1].bindings[0].descriptor_count == 0U &&
                      plan.shared_sets[1].bindings[0].flags ==
                          (R5RenderGraphDescriptorPartiallyBound |
                           R5RenderGraphDescriptorUpdateAfterBind |
                           R5RenderGraphDescriptorUpdateUnusedWhilePending),
                  "runtime bindless arrays must retain their Vulkan feature requirements") &&
           expect(plan.nodes.size() == 2U && plan.nodes[0].node_id == "compute" &&
                      plan.nodes[0].local_set.descriptor_set == 2U &&
                      plan.nodes[0].local_set.bindings.size() == 1U,
                  "node-local graph resources must remain in set two") &&
           expect(plan.nodes[0].push_constants.size() == 1U &&
                      plan.nodes[0].push_constants[0].size == 4U &&
                      plan.nodes[0].push_constants[0].stages ==
                          r5_shader_stage_bit(R5ShaderStage::Compute),
                  "reflected push-constant ranges must lower with stage visibility") &&
           expect(plan.nodes[1].local_set.bindings.empty(),
                  "nodes without graph-local descriptors still retain an empty set-two plan");
}

bool rejects_incomplete_or_incompatible_artifacts_transactionally()
{
    std::vector<R5RenderGraphShaderContract> contracts = {
        contract("compute", R5ShaderStage::Compute),
        contract("fragment", R5ShaderStage::Fragment),
    };
    std::string diagnostics;
    if (!link_r5_render_graph_shader_contracts(contracts, diagnostics))
        return expect(false, "the shared test contracts must link");
    std::vector<R5RenderGraphShaderArtifact> artifacts = {
        artifact(contracts[0]), artifact(contracts[1])};

    R5RenderGraphLayoutPlan plan;
    plan.nodes.push_back({"prior", {2U, false, {}}, {}});
    const R5RenderGraphLayoutPlan prior = plan;
    if (!expect(!build_r5_render_graph_layout_plan(
                    contracts, std::span{artifacts.data(), 1U}, plan, diagnostics),
                "missing node artifacts must reject layout lowering") ||
        !expect(plan == prior, "failed artifact matching must preserve the prior plan"))
    {
        return false;
    }

    artifacts[1].stages[0].metadata.descriptors[0].block_size = 32U;
    artifacts[1].stages[0].metadata.descriptors[0].members[0].size = 32U;
    return expect(!build_r5_render_graph_layout_plan(contracts, artifacts, plan, diagnostics),
                  "shared buffer-layout drift must reject graph lowering") &&
           expect(diagnostics.find("builtin.frame.constants") != std::string::npos,
                  "shared layout diagnostics must name the semantic") &&
           expect(plan == prior,
                  "failed shared layout merging must preserve the prior plan");
}
} // namespace r5_render_graph_layout_tests

int R5RenderGraphLayoutTests(int, char**)
{
    using namespace r5_render_graph_layout_tests;

    const bool passed = lowers_shared_and_local_layouts() &&
                        rejects_incomplete_or_incompatible_artifacts_transactionally();
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
