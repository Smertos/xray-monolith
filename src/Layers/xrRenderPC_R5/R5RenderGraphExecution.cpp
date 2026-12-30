#include "R5RenderGraphExecution.h"

#include <algorithm>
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

struct ResolvedBuffer
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;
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
            image.format == VK_FORMAT_D32_SFLOAT ?
                VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
            barrier.source_stage_mask, barrier.source_access_mask,
            barrier.destination_stage_mask, barrier.destination_access_mask,
            barrier.old_layout, barrier.new_layout});
    }
    return true;
}

bool resolve_buffer(const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalBuffer> external_buffers,
    std::string_view source, ResolvedBuffer& resolved,
    std::string& diagnostics)
{
    const auto owned = std::ranges::find(generation.buffers, source,
        &R5RenderGraphVulkanBufferResource::source);
    if (owned != generation.buffers.end())
    {
        const VkBuffer buffer = owned->for_frame(frame_index);
        if (buffer == VK_NULL_HANDLE || owned->size == 0)
        {
            diagnostics = "Graph buffer '" + std::string(source) +
                "' is unavailable for this frame-in-flight index";
            return false;
        }
        resolved = {buffer, 0, owned->size};
        return true;
    }
    const auto external = std::ranges::find(external_buffers, source,
        &R5RenderGraphExternalBuffer::source);
    if (external == external_buffers.end() ||
        external->buffer == VK_NULL_HANDLE || external->size == 0)
    {
        diagnostics = "Graph buffer '" + std::string(source) +
            "' could not resolve to an owned or external buffer";
        return false;
    }
    resolved = {external->buffer, external->offset, external->size};
    return true;
}

bool resolve_buffer_barriers(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalBuffer> external_buffers,
    std::span<const R5RenderGraphBufferBarrierPlan> barriers,
    std::vector<R5RenderGraphFrameBufferBarrier>& resolved,
    std::string& diagnostics)
{
    for (const R5RenderGraphBufferBarrierPlan& barrier : barriers)
    {
        ResolvedBuffer buffer;
        if (!resolve_buffer(generation, frame_index, external_buffers,
                barrier.source, buffer, diagnostics))
        {
            return false;
        }
        resolved.push_back({barrier.source, buffer.buffer, buffer.offset,
            buffer.size,
            barrier.source_stage_mask, barrier.source_access_mask,
            barrier.destination_stage_mask,
            barrier.destination_access_mask});
    }
    return true;
}

void write_depth(R5RenderGraphFrameDepthAttachment& attachment)
{
    attachment.layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    attachment.store_operation = VK_ATTACHMENT_STORE_OP_STORE;
}
} // namespace

std::vector<R5RenderGraphVulkanDescriptorWrite>
build_r5_render_graph_external_buffer_descriptor_writes(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalBuffer> external_buffers)
{
    std::vector<R5RenderGraphVulkanDescriptorWrite> writes;
    writes.reserve(generation.resource_plan.buffer_descriptors.size());
    for (const R5RenderGraphBufferDescriptorPlan& descriptor :
        generation.resource_plan.buffer_descriptors)
    {
        if (descriptor.descriptor_set == 1)
            continue;
        const auto external = std::ranges::find(external_buffers,
            descriptor.source, &R5RenderGraphExternalBuffer::source);
        if (external == external_buffers.end())
            continue;
        writes.push_back({descriptor.descriptor_set, frame_index,
            descriptor.node_id, descriptor.binding, 0, descriptor.kind, {},
            {external->buffer, external->offset, external->size}});
    }
    return writes;
}

bool R5RenderGraphFrameGraphicsNode::operator==(
    const R5RenderGraphFrameGraphicsNode& other) const
{
    return node_id == other.node_id && pass == other.pass && operation == other.operation &&
        render_area.offset.x == other.render_area.offset.x &&
        render_area.offset.y == other.render_area.offset.y &&
        render_area.extent.width == other.render_area.extent.width &&
        render_area.extent.height == other.render_area.extent.height &&
        pipeline == other.pipeline && pipeline_layout == other.pipeline_layout &&
        descriptor_sets == other.descriptor_sets &&
        memory_reuse == other.memory_reuse &&
        image_barriers == other.image_barriers &&
        buffer_barriers == other.buffer_barriers &&
        color_attachments == other.color_attachments &&
        depth_attachment == other.depth_attachment &&
        indirect_buffer == other.indirect_buffer &&
        indirect_offset == other.indirect_offset &&
        indirect_count_buffer == other.indirect_count_buffer &&
        indirect_count_offset == other.indirect_count_offset &&
        indirect_max_draw_count == other.indirect_max_draw_count &&
        ordered_stream == other.ordered_stream &&
        vertex_count == other.vertex_count;
}

bool resolve_r5_render_graph_frame_execution(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    const R5RenderGraphSynchronizationPlan& synchronization_plan,
    std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalImage> external_images,
    std::span<const R5RenderGraphExternalBuffer> external_buffers,
    R5RenderGraphFrameExecution& execution, std::string& diagnostics)
{
    diagnostics.clear();
    if (frame_index >= generation.frame_descriptors.size() ||
        generation.material_descriptors == VK_NULL_HANDLE)
    {
        diagnostics = "Render-graph frame descriptor index is unavailable";
        return false;
    }
    if (generation.vulkan_rendering_plan.nodes.size() +
            generation.vulkan_rendering_plan.compute_nodes.size() !=
        generation.synchronization_plan.nodes.size() ||
        synchronization_plan.nodes.size() > generation.synchronization_plan.nodes.size())
    {
        diagnostics =
            "Render-graph rendering and synchronization node counts disagree";
        return false;
    }

    R5RenderGraphFrameExecution candidate;
    candidate.nodes.reserve(generation.vulkan_rendering_plan.nodes.size());
    candidate.compute_nodes.reserve(
        generation.vulkan_rendering_plan.compute_nodes.size());
    candidate.steps.reserve(synchronization_plan.nodes.size());
    for (const R5RenderGraphNodeSynchronizationPlan& synchronization : synchronization_plan.nodes)
    {
        const auto compute = std::ranges::find(
            generation.vulkan_rendering_plan.compute_nodes,
            synchronization.node_id,
            &R5RenderGraphVulkanComputeNodePlan::node_id);
        if (compute != generation.vulkan_rendering_plan.compute_nodes.end())
        {
            const auto handles = std::ranges::find(generation.nodes,
                compute->node_id, &R5RenderGraphVulkanNodeLayouts::node_id);
            if (handles == generation.nodes.end() ||
                frame_index >= handles->frame_descriptors.size() ||
                handles->pipeline == VK_NULL_HANDLE ||
                handles->compute_pipeline == VK_NULL_HANDLE)
            {
                diagnostics = "Compute node '" + compute->node_id +
                    "' has inconsistent execution handles";
                return false;
            }
            R5RenderGraphFrameComputeNode node;
            node.node_id = compute->node_id;
            node.memory_reuse = synchronization.memory_reuse;
            node.pipeline = handles->compute_pipeline;
            node.pipeline_layout = handles->pipeline;
            node.element_count = compute->element_count;
            node.view_index = compute->view_index;
            node.skin_batches = compute->skin_batches;
            node.descriptor_sets = {generation.frame_descriptors[frame_index],
                generation.material_descriptors,
                handles->frame_descriptors[frame_index]};
            if (!resolve_barriers(generation, frame_index, external_images,
                    synchronization.image_barriers, node.image_barriers,
                    diagnostics) ||
                !resolve_buffer_barriers(generation, frame_index,
                    external_buffers, synchronization.buffer_barriers,
                    node.buffer_barriers, diagnostics))
            {
                return false;
            }
            const std::string output_prefix = compute->node_id + ".";
            for (const R5RenderGraphBufferResourcePlan& planned :
                generation.resource_plan.buffers)
            {
                if ((planned.usage &
                        R5RenderGraphBufferTransferDestination) == 0 ||
                    !planned.source.starts_with(output_prefix))
                {
                    continue;
                }
                ResolvedBuffer clear;
                if (!resolve_buffer(generation, frame_index, external_buffers,
                        planned.source, clear, diagnostics))
                {
                    return false;
                }
                node.buffer_clears.push_back({planned.source, clear.buffer,
                    clear.offset, clear.size, 0U});
            }
            candidate.steps.push_back({R5RenderGraphFrameStepKind::Compute,
                candidate.compute_nodes.size()});
            candidate.compute_nodes.push_back(std::move(node));
            continue;
        }

        const auto rendering = std::ranges::find(
            generation.vulkan_rendering_plan.nodes, synchronization.node_id,
            &R5RenderGraphVulkanGraphicsNodePlan::node_id);
        if (rendering == generation.vulkan_rendering_plan.nodes.end())
        {
            diagnostics = "Synchronization node '" +
                synchronization.node_id + "' has no executable pipeline";
            return false;
        }

        R5RenderGraphFrameGraphicsNode node;
        node.node_id = rendering->node_id;
        node.pass = synchronization.pass;
        node.memory_reuse = synchronization.memory_reuse;
        node.operation = rendering->operation;
        node.vertex_count = rendering->vertex_count;
        node.ordered_stream = rendering->ordered_stream;
        node.render_area = rendering->render_area;
        if (rendering->operation != R5RenderGraphGraphicsOperation::DrawUi)
        {
            const auto handles = std::ranges::find(generation.nodes,
                rendering->node_id, &R5RenderGraphVulkanNodeLayouts::node_id);
            if (handles == generation.nodes.end() ||
                frame_index >= handles->frame_descriptors.size() ||
                handles->pipeline == VK_NULL_HANDLE ||
                handles->graphics_pipeline == VK_NULL_HANDLE)
            {
                diagnostics = "Graphics node '" + rendering->node_id +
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
                diagnostics) ||
            !resolve_buffer_barriers(generation, frame_index,
                external_buffers, synchronization.buffer_barriers,
                node.buffer_barriers, diagnostics))
        {
            return false;
        }
        for (const R5RenderGraphVulkanColorAttachmentPlan& attachment :
            rendering->color_attachments)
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
        if (rendering->depth_attachment)
        {
            const R5RenderGraphVulkanDepthAttachmentPlan& attachment =
                *rendering->depth_attachment;
            ResolvedImage image;
            if (!resolve_image(generation, frame_index, external_images,
                    attachment.source, image, diagnostics) ||
                image.format != attachment.format)
            {
                if (diagnostics.empty())
                {
                    diagnostics = "Graphics depth attachment '" +
                        attachment.source + "' resolved to the wrong format";
                }
                return false;
            }
            node.depth_attachment = {attachment.source, image.image,
                image.view, image.format, attachment.load_operation,
                attachment.store_operation, attachment.layout};
        }
        const bool indexed = rendering->operation ==
            R5RenderGraphGraphicsOperation::DrawIndexedIndirect;
        if (indexed || rendering->operation ==
                R5RenderGraphGraphicsOperation::DrawIndirect)
        {
            ResolvedBuffer indirect;
            ResolvedBuffer count;
            if (!resolve_buffer(generation, frame_index, external_buffers,
                    rendering->work_source, indirect, diagnostics) ||
                !resolve_buffer(generation, frame_index, external_buffers,
                    rendering->work_count_source, count, diagnostics))
            {
                return false;
            }
            const auto planned = std::ranges::find(
                generation.resource_plan.buffers, rendering->work_source,
                &R5RenderGraphBufferResourcePlan::source);
            if (planned == generation.resource_plan.buffers.end() ||
                planned->element_size != (indexed ? sizeof(VkDrawIndexedIndirectCommand) :
                    sizeof(VkDrawIndirectCommand)))
            {
                diagnostics = "Indirect stream '" + rendering->work_source +
                    "' has an incompatible command stride";
                return false;
            }
            const auto count_planned = std::ranges::find(
                generation.resource_plan.buffers,
                rendering->work_count_source,
                &R5RenderGraphBufferResourcePlan::source);
            if (count_planned == generation.resource_plan.buffers.end() ||
                count_planned->element_size != sizeof(std::uint32_t) ||
                count_planned->element_capacity != 1U ||
                (count_planned->usage & R5RenderGraphBufferIndirect) == 0)
            {
                diagnostics = "Indirect count buffer '" +
                    rendering->work_count_source +
                    "' has an incompatible layout";
                return false;
            }
            node.indirect_buffer = indirect.buffer;
            node.indirect_offset = indirect.offset;
            node.indirect_count_buffer = count.buffer;
            node.indirect_count_offset = count.offset;
            node.indirect_max_draw_count = planned->element_capacity;
        }
        candidate.steps.push_back({R5RenderGraphFrameStepKind::Graphics,
            candidate.nodes.size()});
        // One pass has one layout, also where some of its nodes only test the depth.
        if (node.depth_attachment && !candidate.nodes.empty() &&
            candidate.nodes.back().pass == node.pass &&
            candidate.nodes.back().depth_attachment->layout != node.depth_attachment->layout)
        {
            for (R5RenderGraphFrameGraphicsNode& member : candidate.nodes)
            {
                if (member.pass == node.pass)
                    write_depth(*member.depth_attachment);
            }
            write_depth(*node.depth_attachment);
        }
        candidate.nodes.push_back(std::move(node));
    }
    if (!resolve_barriers(generation, frame_index, external_images,
            synchronization_plan.final_image_barriers,
            candidate.final_image_barriers, diagnostics))
    {
        return false;
    }
    execution = std::move(candidate);
    return true;
}

bool R5RenderGraphExecutionCache::update_frame_buffers(
    std::span<const R5RenderGraphExternalBuffer> external_buffers)
{
    for (const FrameBuffer& entry : frame_buffers_)
    {
        if (entry.buffer >= external_buffers.size())
            return false;
        const R5RenderGraphExternalBuffer& buffer = external_buffers[entry.buffer];
        if (buffer.source != entry.barrier->source || buffer.buffer == VK_NULL_HANDLE ||
            buffer.size == 0)
        {
            return false;
        }
        entry.barrier->buffer = buffer.buffer;
        entry.barrier->offset = buffer.offset;
        entry.barrier->size = buffer.size;
    }
    return true;
}

const R5RenderGraphFrameExecution* R5RenderGraphExecutionCache::resolve(
    const R5RenderGraphVulkanLayoutGeneration& generation,
    const R5RenderGraphSynchronizationPlan& synchronization_plan, std::uint32_t frame_index,
    std::span<const R5RenderGraphExternalImage> external_images,
    std::span<const R5RenderGraphExternalBuffer> external_buffers, std::string& diagnostics)
{
    // The names of the images can belong to the generation, so it comes first.
    if (valid_ && generation_ == generation.generation &&
        pipeline_reloads_ == generation.pipeline_reloads &&
        plan_version_ == synchronization_plan.version && frame_index_ == frame_index &&
        std::ranges::equal(images_, external_images) && update_frame_buffers(external_buffers))
    {
        diagnostics.clear();
        return &execution_;
    }

    valid_ = false;
    frame_buffers_.clear();
    if (!resolve_r5_render_graph_frame_execution(generation, synchronization_plan, frame_index,
            external_images, external_buffers, execution_, diagnostics))
    {
        return nullptr;
    }
    const auto find_frame_buffers = [&](std::vector<R5RenderGraphFrameBufferBarrier>& barriers) {
        for (R5RenderGraphFrameBufferBarrier& barrier : barriers)
        {
            if (std::ranges::contains(generation.buffers, barrier.source,
                    &R5RenderGraphVulkanBufferResource::source))
                continue;
            const auto external = std::ranges::find(external_buffers, barrier.source,
                &R5RenderGraphExternalBuffer::source);
            frame_buffers_.push_back({&barrier,
                static_cast<std::size_t>(external - external_buffers.begin())});
        }
    };
    const auto external = [&](VkBuffer buffer) {
        return std::ranges::contains(external_buffers, buffer, &R5RenderGraphExternalBuffer::buffer);
    };
    // No graph takes its draw commands or what it clears from a buffer of the frame.
    bool reusable = true;
    for (R5RenderGraphFrameGraphicsNode& node : execution_.nodes)
    {
        find_frame_buffers(node.buffer_barriers);
        reusable &= node.indirect_buffer == VK_NULL_HANDLE ||
            (!external(node.indirect_buffer) && !external(node.indirect_count_buffer));
    }
    for (R5RenderGraphFrameComputeNode& node : execution_.compute_nodes)
    {
        find_frame_buffers(node.buffer_barriers);
        reusable &= std::ranges::none_of(node.buffer_clears, external,
            &R5RenderGraphFrameBufferClear::buffer);
    }
    images_.assign(external_images.begin(), external_images.end());
    generation_ = generation.generation;
    pipeline_reloads_ = generation.pipeline_reloads;
    plan_version_ = synchronization_plan.version;
    frame_index_ = frame_index;
    valid_ = reusable;
    return &execution_;
}
} // namespace xray::render::r5
