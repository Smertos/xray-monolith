#include "R5RenderGraphExecution.h"

#include <ranges>

namespace xray::render::r5
{
namespace
{
struct ResolvedImage
{
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
};

bool resolve_image(const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalImage> external_images,
    std::string_view source, ResolvedImage& resolved,
    std::string& diagnostics)
{
    const auto owned = std::ranges::find(
        generation.images, source, &R5RenderGraphVulkanImageResource::source);
    if (owned != generation.images.end())
    {
        if (frame_index >= owned->images.size() ||
            frame_index >= owned->views.size() ||
            owned->images[frame_index] == VK_NULL_HANDLE ||
            owned->views[frame_index] == VK_NULL_HANDLE ||
            owned->format == VK_FORMAT_UNDEFINED)
        {
            diagnostics = "Graph image '" + std::string(source) +
                "' is unavailable for this frame-in-flight index";
            return false;
        }
        resolved = {owned->images[frame_index], owned->views[frame_index],
            owned->format};
        return true;
    }

    const auto planned = std::ranges::find(
        generation.resource_plan.images, source,
        &R5RenderGraphImageResourcePlan::source);
    const auto external = std::ranges::find(
        external_images, source, &R5RenderGraphExternalImage::source);
    if (planned == generation.resource_plan.images.end() ||
        planned->lifetime != R5RenderGraphImageLifetime::External ||
        external == external_images.end() ||
        external->image == VK_NULL_HANDLE || external->view == VK_NULL_HANDLE ||
        external->format == VK_FORMAT_UNDEFINED ||
        (planned->format == R5RenderGraphImageFormat::Rgba16Float &&
            external->format != VK_FORMAT_R16G16B16A16_SFLOAT))
    {
        diagnostics = "Graph image '" + std::string(source) +
            "' could not resolve to an owned or external image";
        return false;
    }
    resolved = {external->image, external->view, external->format};
    return true;
}

bool resolve_barriers(const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalImage> external_images,
    std::span<const R5RenderGraphImageBarrierPlan> barriers,
    std::vector<R5RenderGraphFrameImageBarrier>& resolved,
    std::string& diagnostics)
{
    for (const R5RenderGraphImageBarrierPlan& barrier : barriers)
    {
        ResolvedImage image;
        if (!resolve_image(generation, frame_index, external_images, barrier.source,
                image, diagnostics))
        {
            return false;
        }
        resolved.push_back({barrier.source, image.image,
            barrier.source_stage_mask, barrier.source_access_mask,
            barrier.destination_stage_mask, barrier.destination_access_mask,
            barrier.old_layout, barrier.new_layout});
    }
    return true;
}
} // namespace

bool R5RenderGraphFrameGraphicsNode::operator==(
    const R5RenderGraphFrameGraphicsNode& other) const
{
    return node_id == other.node_id && operation == other.operation &&
        render_area.offset.x == other.render_area.offset.x &&
        render_area.offset.y == other.render_area.offset.y &&
        render_area.extent.width == other.render_area.extent.width &&
        render_area.extent.height == other.render_area.extent.height &&
        pipeline == other.pipeline && pipeline_layout == other.pipeline_layout &&
        descriptor_sets == other.descriptor_sets &&
        image_barriers == other.image_barriers &&
        color_attachments == other.color_attachments;
}

bool resolve_r5_render_graph_frame_execution(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalImage> external_images,
    R5RenderGraphFrameExecution& execution, std::string& diagnostics)
{
    diagnostics.clear();
    if (frame_index >= generation.frame_descriptors.size() ||
        generation.material_descriptors == VK_NULL_HANDLE)
    {
        diagnostics = "Render-graph frame descriptor index is unavailable";
        return false;
    }
    if (generation.vulkan_rendering_plan.nodes.size() !=
        generation.synchronization_plan.nodes.size())
    {
        diagnostics =
            "Render-graph rendering and synchronization node counts disagree";
        return false;
    }

    R5RenderGraphFrameExecution candidate;
    candidate.nodes.reserve(generation.vulkan_rendering_plan.nodes.size());
    for (std::size_t index = 0;
         index < generation.vulkan_rendering_plan.nodes.size(); ++index)
    {
        const R5RenderGraphVulkanGraphicsNodePlan& rendering =
            generation.vulkan_rendering_plan.nodes[index];
        const R5RenderGraphNodeSynchronizationPlan& synchronization =
            generation.synchronization_plan.nodes[index];
        if (synchronization.node_id != rendering.node_id)
        {
            diagnostics = "Graphics node '" + rendering.node_id +
                "' has inconsistent execution handles or ordering";
            return false;
        }

        R5RenderGraphFrameGraphicsNode node;
        node.node_id = rendering.node_id;
        node.operation = rendering.operation;
        node.render_area = rendering.render_area;
        if (rendering.operation == R5RenderGraphGraphicsOperation::Fullscreen)
        {
            const auto handles = std::ranges::find(generation.nodes,
                rendering.node_id, &R5RenderGraphVulkanNodeLayouts::node_id);
            if (handles == generation.nodes.end() ||
                frame_index >= handles->frame_descriptors.size() ||
                handles->pipeline == VK_NULL_HANDLE ||
                handles->graphics_pipeline == VK_NULL_HANDLE)
            {
                diagnostics = "Graphics node '" + rendering.node_id +
                    "' has inconsistent execution handles or ordering";
                return false;
            }
            node.pipeline = handles->graphics_pipeline;
            node.pipeline_layout = handles->pipeline;
            node.descriptor_sets = {generation.frame_descriptors[frame_index],
                generation.material_descriptors,
                handles->frame_descriptors[frame_index]};
        }
        if (!resolve_barriers(generation, frame_index, external_images,
                synchronization.image_barriers, node.image_barriers,
                diagnostics))
        {
            return false;
        }
        for (const R5RenderGraphVulkanColorAttachmentPlan& attachment :
            rendering.color_attachments)
        {
            ResolvedImage image;
            if (!resolve_image(generation, frame_index, external_images,
                    attachment.source, image, diagnostics) ||
                image.format != attachment.format)
            {
                if (diagnostics.empty())
                {
                    diagnostics = "Graphics attachment '" +
                        attachment.source + "' resolved to the wrong format";
                }
                return false;
            }
            node.color_attachments.push_back({attachment.source, image.image,
                image.view, image.format, attachment.load_operation,
                attachment.store_operation, attachment.layout});
        }
        candidate.nodes.push_back(std::move(node));
    }
    if (!resolve_barriers(generation, frame_index, external_images,
            generation.synchronization_plan.final_image_barriers,
            candidate.final_image_barriers, diagnostics))
    {
        return false;
    }
    execution = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
