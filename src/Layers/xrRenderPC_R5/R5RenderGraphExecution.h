#pragma once

#include "R5RenderGraphVulkanLayout.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
struct R5RenderGraphExternalImage
{
    std::string_view source;
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;

    bool operator==(const R5RenderGraphExternalImage&) const = default;
};

struct R5RenderGraphExternalBuffer
{
    std::string source;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;

    bool operator==(const R5RenderGraphExternalBuffer&) const = default;
};

struct R5RenderGraphFrameImageBarrier
{
    std::string source;
    VkImage image = VK_NULL_HANDLE;
    VkImageAspectFlags aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT;
    VkPipelineStageFlags2 source_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 source_access_mask = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 destination_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 destination_access_mask = VK_ACCESS_2_NONE;
    VkImageLayout old_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageLayout new_layout = VK_IMAGE_LAYOUT_UNDEFINED;

    bool operator==(const R5RenderGraphFrameImageBarrier&) const = default;
};

struct R5RenderGraphFrameColorAttachment
{
    std::string source;
    VkImage image = VK_NULL_HANDLE;
    VkImageView image_view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkAttachmentLoadOp load_operation = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store_operation = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    bool operator==(const R5RenderGraphFrameColorAttachment&) const = default;
};

struct R5RenderGraphFrameDepthAttachment
{
    std::string source;
    VkImage image = VK_NULL_HANDLE;
    VkImageView image_view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkAttachmentLoadOp load_operation = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store_operation = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;

    bool operator==(const R5RenderGraphFrameDepthAttachment&) const = default;
};

struct R5RenderGraphFrameBufferBarrier
{
    std::string source;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;
    VkPipelineStageFlags2 source_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 source_access_mask = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 destination_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 destination_access_mask = VK_ACCESS_2_NONE;

    bool operator==(const R5RenderGraphFrameBufferBarrier&) const = default;
};

struct R5RenderGraphFrameBufferClear
{
    std::string source;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;
    std::uint32_t value = 0;

    bool operator==(const R5RenderGraphFrameBufferClear&) const = default;
};

struct R5RenderGraphFrameGraphicsNode
{
    std::string node_id;
    // Nodes in a row with the same number draw in one render pass.
    std::uint32_t pass = 0;
    R5RenderGraphGraphicsOperation operation =
        R5RenderGraphGraphicsOperation::Fullscreen;
    VkRect2D render_area = {};
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 3> descriptor_sets = {};
    R5RenderGraphMemoryReusePlan memory_reuse;
    std::vector<R5RenderGraphFrameImageBarrier> image_barriers;
    std::vector<R5RenderGraphFrameBufferBarrier> buffer_barriers;
    std::vector<R5RenderGraphFrameColorAttachment> color_attachments;
    std::optional<R5RenderGraphFrameDepthAttachment> depth_attachment;
    VkBuffer indirect_buffer = VK_NULL_HANDLE;
    VkDeviceSize indirect_offset = 0;
    VkBuffer indirect_count_buffer = VK_NULL_HANDLE;
    VkDeviceSize indirect_count_offset = 0;
    std::uint32_t indirect_max_draw_count = 0;
    std::uint32_t vertex_count = 3;
    R5OrderedStream ordered_stream = R5OrderedStream::None;

    bool operator==(const R5RenderGraphFrameGraphicsNode& other) const;
};

struct R5RenderGraphFrameComputeNode
{
    std::string node_id;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 3> descriptor_sets = {};
    std::vector<R5RenderGraphFrameBufferClear> buffer_clears;
    R5RenderGraphMemoryReusePlan memory_reuse;
    std::vector<R5RenderGraphFrameImageBarrier> image_barriers;
    std::vector<R5RenderGraphFrameBufferBarrier> buffer_barriers;
    std::uint32_t element_count = 0;
    std::uint32_t view_index = 0;
    R5RenderGraphComputeWork work = R5RenderGraphComputeWork::Elements;

    bool operator==(const R5RenderGraphFrameComputeNode&) const = default;
};

enum class R5RenderGraphFrameStepKind : std::uint8_t
{
    Compute,
    Graphics,
};

struct R5RenderGraphFrameStep
{
    R5RenderGraphFrameStepKind kind = R5RenderGraphFrameStepKind::Graphics;
    std::size_t index = 0;

    bool operator==(const R5RenderGraphFrameStep&) const = default;
};

struct R5RenderGraphFrameExecution
{
    std::vector<R5RenderGraphFrameGraphicsNode> nodes;
    std::vector<R5RenderGraphFrameComputeNode> compute_nodes;
    std::vector<R5RenderGraphFrameStep> steps;
    std::vector<R5RenderGraphFrameImageBarrier> final_image_barriers;

    bool operator==(const R5RenderGraphFrameExecution&) const = default;
};

// Keeps a resolved graph while the graph and the images stay the same. The buffers of
// the frame lie elsewhere each time, so their barriers are updated.
class R5RenderGraphExecutionCache
{
public:
    // Null after an error.
    const R5RenderGraphFrameExecution* resolve(
        const R5RenderGraphVulkanLayoutGeneration& generation,
        const R5RenderGraphSynchronizationPlan& synchronization_plan,
        std::uint32_t frame_index,
        std::span<const R5RenderGraphExternalImage> external_images,
        std::span<const R5RenderGraphExternalBuffer> external_buffers,
        std::string& diagnostics);

private:
    struct FrameBuffer
    {
        R5RenderGraphFrameBufferBarrier* barrier = nullptr;
        std::size_t buffer = 0;
    };

    bool update_frame_buffers(std::span<const R5RenderGraphExternalBuffer> external_buffers);

    bool valid_ = false;
    std::uint64_t generation_ = 0;
    std::uint64_t pipeline_reloads_ = 0;
    std::uint64_t plan_version_ = 0;
    std::uint32_t frame_index_ = 0;
    std::vector<R5RenderGraphExternalImage> images_;
    R5RenderGraphFrameExecution execution_;
    std::vector<FrameBuffer> frame_buffers_;
};

std::vector<R5RenderGraphVulkanDescriptorWrite>
build_r5_render_graph_external_buffer_descriptor_writes(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalBuffer> external_buffers);

// The plan is that of the generation, or one for fewer nodes.
bool resolve_r5_render_graph_frame_execution(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    const R5RenderGraphSynchronizationPlan& synchronization_plan,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalImage> external_images,
    std::span<const R5RenderGraphExternalBuffer> external_buffers,
    R5RenderGraphFrameExecution& execution, std::string& diagnostics);
} // namespace xray::render::r5
