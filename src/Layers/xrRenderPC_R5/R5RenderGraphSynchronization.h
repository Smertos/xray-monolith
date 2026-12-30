#pragma once

#include "R5RenderGraphResources.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
// All ways in which the graph writes. VK_ACCESS_2_MEMORY_WRITE_BIT also stands for writes
// of the CPU, and for these a driver can throw away the contents of every cache.
constexpr VkAccessFlags2 R5RenderGraphWrites = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT |
    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
    VK_ACCESS_2_TRANSFER_WRITE_BIT;

struct R5RenderGraphImageBarrierPlan
{
    std::string source;
    VkPipelineStageFlags2 source_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 source_access_mask = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 destination_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 destination_access_mask = VK_ACCESS_2_NONE;
    VkImageLayout old_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageLayout new_layout = VK_IMAGE_LAYOUT_UNDEFINED;

    bool operator==(const R5RenderGraphImageBarrierPlan&) const = default;
};

struct R5RenderGraphBufferBarrierPlan
{
    std::string source;
    VkPipelineStageFlags2 source_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 source_access_mask = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 destination_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 destination_access_mask = VK_ACCESS_2_NONE;

    bool operator==(const R5RenderGraphBufferBarrierPlan&) const = default;
};

// For the transients that a batch uses first in the frame. A barrier of a
// resource covers only accesses through that resource, but the memory may hold
// writes through another one. The Vulkan specification requires those to be
// available before a layout transition ("Image Layout Transitions"), and a
// transition comes after the availability operations of its whole command.
struct R5RenderGraphMemoryReusePlan
{
    // Zero when the batch is not the first user of any transient.
    VkPipelineStageFlags2 destination_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 destination_access_mask = VK_ACCESS_2_NONE;
    VkAccessFlags2 source_access_mask = R5RenderGraphWrites;

    bool operator==(const R5RenderGraphMemoryReusePlan&) const = default;
};

struct R5RenderGraphNodeSynchronizationPlan
{
    std::string node_id;
    // Nodes in a row with the same number draw in one render pass.
    std::uint32_t pass = 0;
    // These are for the whole batch of nodes that starts with this one.
    R5RenderGraphMemoryReusePlan memory_reuse;
    std::vector<R5RenderGraphImageBarrierPlan> image_barriers;
    std::vector<R5RenderGraphBufferBarrierPlan> buffer_barriers;

    bool operator==(const R5RenderGraphNodeSynchronizationPlan&) const = default;
};

// How a node, a render pass, or nodes that read one after another use a resource.
struct R5RenderGraphUse
{
    std::string source;
    bool reads = false;
    bool writes = false;
    VkPipelineStageFlags2 stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access_mask = VK_ACCESS_2_NONE;
    // Buffers have none.
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    R5RenderGraphNodeGroup first = {};
    R5RenderGraphNodeGroup last = {};

    void add(const R5RenderGraphUse& other)
    {
        reads = reads || other.reads;
        writes = writes || other.writes;
        stage_mask |= other.stage_mask;
        access_mask |= other.access_mask;
        last = other.last;
    }
};

struct R5RenderGraphNodeUses
{
    std::string node_id;
    R5RenderGraphNodeGroup group;
    std::vector<R5RenderGraphUse> images;
    std::vector<R5RenderGraphUse> buffers;
};

struct R5RenderGraphUses
{
    // In the order of the compiled graph.
    std::vector<R5RenderGraphNodeUses> nodes;
    // Only the images and buffers.
    R5RenderGraphResourcePlan resources;
    // What the frame before, or the owner of the same memory, may have done.
    VkAccessFlags2 earlier_writes = R5RenderGraphWrites;
};

struct R5RenderGraphSynchronizationPlan
{
    std::vector<R5RenderGraphNodeSynchronizationPlan> nodes;
    std::vector<R5RenderGraphImageBarrierPlan> final_image_barriers;
    // Each plan for the same graph needs another one, because its results are kept.
    std::uint64_t version = 0;
    // For r5_synchronize_active_nodes. Only the plan for all nodes has it.
    std::shared_ptr<const R5RenderGraphUses> uses;

    bool operator==(const R5RenderGraphSynchronizationPlan&) const = default;
};

// Sampled depth keeps the read-only attachment layout, so that one node can
// test against the scene depth and sample it.
constexpr VkImageLayout r5_render_graph_sampled_layout(bool depth) noexcept
{
    return depth ? VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL :
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

bool build_r5_render_graph_synchronization_plan(
    const R5RenderGraphDescription& description,
    const R5CompiledRenderGraph& compiled,
    const R5RenderGraphResourcePlan& resources,
    R5RenderGraphSynchronizationPlan& plan, std::string& diagnostics);

// The plan for a frame without the nodes that are zero in `active`. These have no barriers
// either. What they would have written holds garbage, so nobody may depend on it.
bool r5_synchronize_active_nodes(const R5RenderGraphUses& uses,
    std::span<const std::uint8_t> active, R5RenderGraphSynchronizationPlan& plan,
    std::string& diagnostics);
} // namespace xray::render::r5
