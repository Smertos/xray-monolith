#ifdef XR_MODULES
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure2;
#endif
#ifndef XR_MODULES
#include "R5RenderGraphLayout.h"

#include "R5ProgramLayout.h"
#endif

#include <algorithm>
#include <iterator>
#include <utility>

namespace xray::render::r5
{
namespace
{
bool same_block_layout(const R5RenderGraphDescriptorBindingLayout& left,
                       const R5ProgramDescriptor& right)
{
    if (left.block_size != right.descriptor.block_size ||
        left.block_members.size() != right.descriptor.members.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < left.block_members.size(); ++index)
    {
        if (left.block_members[index].offset != right.descriptor.members[index].offset ||
            left.block_members[index].size != right.descriptor.members[index].size)
        {
            return false;
        }
    }
    return true;
}

const R5RenderGraphShaderBindingContract* contract_binding(
    const R5RenderGraphShaderContract& contract, std::uint32_t descriptor_set,
    std::uint32_t binding)
{
    const auto found = std::ranges::find_if(contract.bindings, [&](const auto& candidate) {
        return candidate.descriptor_set == descriptor_set && candidate.binding == binding;
    });
    return found == contract.bindings.end() ? nullptr : &*found;
}

R5RenderGraphDescriptorBindingLayout lower_binding(
    const R5ProgramDescriptor& descriptor, const R5RenderGraphShaderBindingContract& contract,
    bool shared)
{
    R5RenderGraphDescriptorBindingLayout result;
    result.semantic_source = contract.semantic_source;
    if (!shared)
        result.shader_resource_name = contract.resource_name;
    result.binding = descriptor.descriptor.binding;
    result.kind = descriptor.descriptor.kind;
    result.descriptor_count = descriptor.descriptor.array_count;
    result.block_size = descriptor.descriptor.block_size;
    result.block_members = descriptor.descriptor.members;
    result.stages = descriptor.stages;
    if (result.descriptor_count == 0U)
    {
        result.flags = R5RenderGraphDescriptorPartiallyBound |
                       R5RenderGraphDescriptorUpdateAfterBind |
                       R5RenderGraphDescriptorUpdateUnusedWhilePending;
    }
    return result;
}

bool merge_shared_binding(R5RenderGraphDescriptorSetLayout& set,
                          const R5ProgramDescriptor& descriptor,
                          const R5RenderGraphShaderBindingContract& contract,
                          std::string& diagnostics)
{
    const auto existing = std::ranges::find_if(set.bindings, [&](const auto& candidate) {
        return candidate.binding == descriptor.descriptor.binding;
    });
    if (existing == set.bindings.end())
    {
        set.bindings.push_back(lower_binding(descriptor, contract, true));
        set.update_after_bind = set.update_after_bind || descriptor.descriptor.array_count == 0U;
        return true;
    }
    if (existing->semantic_source != contract.semantic_source ||
        existing->kind != descriptor.descriptor.kind ||
        existing->descriptor_count != descriptor.descriptor.array_count ||
        !same_block_layout(*existing, descriptor))
    {
        diagnostics = "Shared descriptor layout for semantic '" + contract.semantic_source +
                      "' is incompatible across shader nodes";
        return false;
    }
    existing->stages |= descriptor.stages;
    return true;
}
} // namespace

bool build_r5_render_graph_layout_plan(
    std::span<const R5RenderGraphShaderContract> contracts,
    std::span<const R5RenderGraphShaderArtifact> artifacts, R5RenderGraphLayoutPlan& plan,
    std::string& diagnostics)
{
    diagnostics.clear();
    const std::vector<R5RenderGraphShaderContract> original(contracts.begin(), contracts.end());
    auto linked = original;
    if (!link_r5_render_graph_shader_contracts(linked, diagnostics))
        return false;
    if (linked != original)
    {
        diagnostics = "Shader contracts must be graph-linked before layout lowering";
        return false;
    }
    if (artifacts.size() != contracts.size())
    {
        diagnostics = "Render-graph shader artifact count does not match its contracts";
        return false;
    }

    R5RenderGraphLayoutPlan candidate;
    candidate.shared_sets = {{0U, false, {}}, {1U, false, {}}};
    candidate.nodes.reserve(contracts.size());
    for (const auto& contract : contracts)
    {
        const auto artifact_count = std::ranges::count_if(artifacts, [&](const auto& artifact) {
            return artifact.node_id == contract.node_id;
        });
        if (artifact_count != 1)
        {
            diagnostics = "Node '" + contract.node_id +
                          "' requires exactly one compiled shader artifact";
            return false;
        }
        const auto artifact = std::ranges::find_if(artifacts, [&](const auto& value) {
            return value.node_id == contract.node_id;
        });

        std::vector<R5SpirvMetadata> metadata;
        metadata.reserve(artifact->stages.size());
        std::ranges::transform(artifact->stages, std::back_inserter(metadata),
                               [](const auto& stage) { return stage.metadata; });
        if (!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics))
            return false;

        std::vector<R5RequiredProgramResource> required;
        required.reserve(contract.bindings.size());
        for (const auto& binding : contract.bindings)
        {
            required.push_back({binding.descriptor_set, binding.binding, binding.kind,
                                binding.semantic_source, binding.resource_name});
        }
        R5ProgramLayout reflected_layout;
        if (!build_r5_program_layout(metadata, required, reflected_layout, diagnostics))
            return false;

        R5RenderGraphNodeLayout node;
        node.node_id = contract.node_id;
        node.local_set.descriptor_set = 2U;
        for (const auto& descriptor : reflected_layout.descriptors)
        {
            const std::uint32_t descriptor_set = descriptor.descriptor.descriptor_set;
            const auto* binding = contract_binding(
                contract, descriptor_set, descriptor.descriptor.binding);
            if (!binding || descriptor_set > 2U)
            {
                diagnostics = "Node '" + contract.node_id +
                              "' contains a descriptor outside its linked ABI";
                return false;
            }
            if (descriptor_set < 2U)
            {
                if (!merge_shared_binding(candidate.shared_sets[descriptor_set], descriptor,
                                          *binding, diagnostics))
                {
                    return false;
                }
            }
            else
            {
                node.local_set.bindings.push_back(lower_binding(descriptor, *binding, false));
                node.local_set.update_after_bind =
                    node.local_set.update_after_bind || descriptor.descriptor.array_count == 0U;
            }
        }
        for (const auto& push_constant : reflected_layout.push_constants)
        {
            node.push_constants.push_back({push_constant.range.offset, push_constant.range.size,
                                           push_constant.stages});
        }
        std::ranges::sort(node.local_set.bindings, {},
                          &R5RenderGraphDescriptorBindingLayout::binding);
        std::ranges::sort(node.push_constants, {}, &R5RenderGraphPushConstantLayout::offset);
        candidate.nodes.push_back(std::move(node));
    }

    for (auto& set : candidate.shared_sets)
    {
        std::ranges::sort(set.bindings, {}, &R5RenderGraphDescriptorBindingLayout::binding);
    }
    std::ranges::sort(candidate.nodes, {}, &R5RenderGraphNodeLayout::node_id);
    plan = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
