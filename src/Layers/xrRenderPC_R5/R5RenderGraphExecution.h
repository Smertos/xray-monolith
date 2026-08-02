#pragma once

#include "R5RenderGraphVulkanLayout.h"

#include <array>
#include <string>
#include <vector>

namespace xray::render::r5
{
struct R5RenderGraphExternalImage
{
    std::string source;
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;

    bool operator==(const R5RenderGraphExternalImage&) const = default;
};

struct R5RenderGraphFrameImageBarrier
{
    std::string source;
    VkImage image = VK_NULL_HANDLE;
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

struct R5RenderGraphFrameGraphicsNode
{
    std::string node_id;
    R5RenderGraphGraphicsOperation operation =
        R5RenderGraphGraphicsOperation::Fullscreen;
    VkRect2D render_area = {};
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 3> descriptor_sets = {};
    std::vector<R5RenderGraphFrameImageBarrier> image_barriers;
    std::vector<R5RenderGraphFrameColorAttachment> color_attachments;

    bool operator==(const R5RenderGraphFrameGraphicsNode& other) const;
};

struct R5RenderGraphFrameExecution
{
    std::vector<R5RenderGraphFrameGraphicsNode> nodes;
    std::vector<R5RenderGraphFrameImageBarrier> final_image_barriers;

    bool operator==(const R5RenderGraphFrameExecution&) const = default;
};

bool resolve_r5_render_graph_frame_execution(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalImage> external_images,
    R5RenderGraphFrameExecution& execution, std::string& diagnostics);
} // namespace xray::render::r5
