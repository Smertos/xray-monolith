#pragma once

#include "R5RenderGraphShaderCompiler.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
enum R5RenderGraphDescriptorBindingFlag : std::uint32_t
{
    R5RenderGraphDescriptorPartiallyBound = 1U << 0U,
    R5RenderGraphDescriptorUpdateAfterBind = 1U << 1U,
    R5RenderGraphDescriptorUpdateUnusedWhilePending = 1U << 2U,
};

struct R5RenderGraphDescriptorBindingLayout
{
    std::string semantic_source;
    std::string shader_resource_name;
    std::uint32_t binding = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
    std::uint32_t descriptor_count = 1;
    std::uint32_t block_size = 0;
    std::vector<R5SpirvBlockMember> block_members;
    R5ShaderStageMask stages = 0;
    std::uint32_t flags = 0;

    bool operator==(const R5RenderGraphDescriptorBindingLayout&) const = default;
};

struct R5RenderGraphDescriptorSetLayout
{
    std::uint32_t descriptor_set = 0;
    bool update_after_bind = false;
    std::vector<R5RenderGraphDescriptorBindingLayout> bindings;

    bool operator==(const R5RenderGraphDescriptorSetLayout&) const = default;
};

struct R5RenderGraphPushConstantLayout
{
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
    R5ShaderStageMask stages = 0;

    bool operator==(const R5RenderGraphPushConstantLayout&) const = default;
};

struct R5RenderGraphNodeLayout
{
    std::string node_id;
    R5RenderGraphDescriptorSetLayout local_set;
    std::vector<R5RenderGraphPushConstantLayout> push_constants;

    bool operator==(const R5RenderGraphNodeLayout&) const = default;
};

struct R5RenderGraphLayoutPlan
{
    std::vector<R5RenderGraphDescriptorSetLayout> shared_sets;
    std::vector<R5RenderGraphNodeLayout> nodes;

    bool operator==(const R5RenderGraphLayoutPlan&) const = default;
};

bool build_r5_render_graph_layout_plan(
    std::span<const R5RenderGraphShaderContract> contracts,
    std::span<const R5RenderGraphShaderArtifact> artifacts, R5RenderGraphLayoutPlan& plan,
    std::string& diagnostics);
} // namespace xray::render::r5
