#include "R5RenderGraphExecution.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace r5_render_graph_execution_tests
{
using namespace xray::render::r5;

template <typename Handle>
Handle handle(std::uintptr_t value)
{
    return (Handle)value;
}

[[noreturn]] void fail(const std::string& message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void require(bool condition, const std::string& message)
{
    if (!condition)
        fail(message);
}

R5RenderGraphVulkanLayoutGeneration generation()
{
    R5RenderGraphVulkanLayoutGeneration result;
    result.resource_plan.images.push_back({"builtin.frame.scene_color",
        "image2d<scene_color>", R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::External,
        R5RenderGraphImageSampled});
    result.resource_plan.images.push_back({"frame.frame",
        std::string(R5PresentFrameType),
        R5RenderGraphImageFormat::ExternalPresent,
        R5RenderGraphImageLifetime::External,
        R5RenderGraphImageColorAttachment});
    R5RenderGraphVulkanNodeLayouts frame_handles;
    frame_handles.node_id = "frame";
    frame_handles.pipeline = handle<VkPipelineLayout>(40);
    frame_handles.graphics_pipeline = handle<VkPipeline>(41);
    frame_handles.frame_descriptors = {
        handle<VkDescriptorSet>(42), handle<VkDescriptorSet>(43)};
    result.nodes.push_back(frame_handles);
    result.frame_descriptors = {
        handle<VkDescriptorSet>(50), handle<VkDescriptorSet>(51)};
    result.material_descriptors = handle<VkDescriptorSet>(52);

    R5RenderGraphVulkanGraphicsNodePlan frame_node;
    frame_node.node_id = "frame";
    frame_node.render_area.extent = {1280, 720};
    frame_node.color_attachments.push_back({"frame.frame", 0,
        VK_FORMAT_B8G8R8A8_SRGB, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
    result.vulkan_rendering_plan.nodes.push_back(std::move(frame_node));

    R5RenderGraphNodeSynchronizationPlan frame_sync;
    frame_sync.node_id = "frame";
    frame_sync.image_barriers.push_back({"builtin.frame.scene_color",
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
    frame_sync.image_barriers.push_back({"frame.frame",
        VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
    result.synchronization_plan.nodes.push_back(std::move(frame_sync));
    result.synchronization_plan.final_image_barriers.push_back({"frame.frame",
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE,
        VK_ACCESS_2_NONE, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR});
    return result;
}

void specialized_ui_nodes_resolve_without_generic_pipeline_handles()
{
    R5RenderGraphVulkanLayoutGeneration source = generation();
    R5RenderGraphVulkanGraphicsNodePlan ui_node;
    ui_node.node_id = "main_ui";
    ui_node.operation = R5RenderGraphGraphicsOperation::DrawUi;
    ui_node.render_area.extent = {1280, 720};
    ui_node.color_attachments.push_back({"main_ui.color", 0,
        VK_FORMAT_R16G16B16A16_SFLOAT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
    source.resource_plan.images.push_back({"main_ui.color",
        "image2d<scene_color>", R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    R5RenderGraphVulkanImageResource image;
    image.source = "main_ui.color";
    image.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    image.images = {handle<VkImage>(70), handle<VkImage>(71)};
    image.views = {handle<VkImageView>(72), handle<VkImageView>(73)};
    source.images.push_back(std::move(image));
    source.vulkan_rendering_plan.nodes.insert(
        source.vulkan_rendering_plan.nodes.begin(), std::move(ui_node));
    R5RenderGraphNodeSynchronizationPlan ui_sync;
    ui_sync.node_id = "main_ui";
    source.synchronization_plan.nodes.insert(
        source.synchronization_plan.nodes.begin(), std::move(ui_sync));

    const std::array external_images = {
        R5RenderGraphExternalImage{"frame.frame", handle<VkImage>(60),
            handle<VkImageView>(61), VK_FORMAT_B8G8R8A8_SRGB},
        R5RenderGraphExternalImage{"builtin.frame.scene_color",
            handle<VkImage>(62), handle<VkImageView>(63),
            VK_FORMAT_R16G16B16A16_SFLOAT},
    };
    R5RenderGraphFrameExecution execution;
    std::string diagnostics;
    require(resolve_r5_render_graph_frame_execution(
                source, 1, external_images, {}, execution, diagnostics),
        diagnostics);
    require(execution.nodes.size() == 2 &&
            execution.nodes[0].operation ==
                R5RenderGraphGraphicsOperation::DrawUi &&
            execution.nodes[0].pipeline == VK_NULL_HANDLE &&
            execution.nodes[0].pipeline_layout == VK_NULL_HANDLE &&
            execution.nodes[0].color_attachments[0].image_view ==
                handle<VkImageView>(73),
        "specialized UI execution required generic pipeline handles");
}

void resolves_a_complete_frame_in_graph_order()
{
    const R5RenderGraphVulkanLayoutGeneration source = generation();
    const std::array external_images = {
        R5RenderGraphExternalImage{"frame.frame", handle<VkImage>(60),
            handle<VkImageView>(61), VK_FORMAT_B8G8R8A8_SRGB},
        R5RenderGraphExternalImage{"builtin.frame.scene_color",
            handle<VkImage>(62), handle<VkImageView>(63),
            VK_FORMAT_R16G16B16A16_SFLOAT},
    };
    R5RenderGraphFrameExecution execution;
    std::string diagnostics;
    require(resolve_r5_render_graph_frame_execution(
                source, 1, external_images, {}, execution, diagnostics),
        diagnostics);
    require(execution.nodes.size() == 1 &&
            execution.nodes[0].node_id == "frame",
        "frame execution did not preserve compiled graph order");
    require(execution.nodes[0].image_barriers.size() == 2 &&
            execution.nodes[0].image_barriers[0].image ==
                external_images[1].image &&
            execution.nodes[0].image_barriers[1].image ==
                external_images[0].image &&
            execution.nodes[0].color_attachments[0].image_view ==
                external_images[0].view,
        "named external graph resources did not resolve");
    require(execution.nodes[0].pipeline == handle<VkPipeline>(41) &&
            execution.nodes[0].pipeline_layout ==
                handle<VkPipelineLayout>(40) &&
            execution.nodes[0].descriptor_sets[0] ==
                handle<VkDescriptorSet>(51) &&
            execution.nodes[0].descriptor_sets[1] ==
                handle<VkDescriptorSet>(52) &&
            execution.nodes[0].descriptor_sets[2] ==
                handle<VkDescriptorSet>(43),
        "graphics node execution lost its pipeline ABI handles");
    require(execution.final_image_barriers.size() == 1 &&
            execution.final_image_barriers[0].image ==
                external_images[0].image &&
            execution.final_image_barriers[0].new_layout ==
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        "final present transition did not resolve");
}

void resolves_compressed_external_sampled_images()
{
    R5RenderGraphVulkanLayoutGeneration source = generation();
    source.resource_plan.images.push_back({"builtin.environment.sky0",
        "texture_cube<environment>",
        R5RenderGraphImageFormat::ExternalSampled,
        R5RenderGraphImageLifetime::External, R5RenderGraphImageSampled});
    source.synchronization_plan.nodes[0].image_barriers.insert(
        source.synchronization_plan.nodes[0].image_barriers.begin(),
        {"builtin.environment.sky0", VK_PIPELINE_STAGE_2_NONE,
            VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
    const std::array external_images = {
        R5RenderGraphExternalImage{"frame.frame", handle<VkImage>(60),
            handle<VkImageView>(61), VK_FORMAT_B8G8R8A8_SRGB},
        R5RenderGraphExternalImage{"builtin.frame.scene_color",
            handle<VkImage>(62), handle<VkImageView>(63),
            VK_FORMAT_R16G16B16A16_SFLOAT},
        R5RenderGraphExternalImage{"builtin.environment.sky0",
            handle<VkImage>(64), handle<VkImageView>(65),
            VK_FORMAT_BC3_UNORM_BLOCK},
    };
    R5RenderGraphFrameExecution execution;
    std::string diagnostics;
    require(resolve_r5_render_graph_frame_execution(
                source, 1, external_images, {}, execution, diagnostics),
        diagnostics);
    require(execution.nodes[0].image_barriers[0].image ==
                external_images[2].image,
        "compressed external sampled image did not resolve by semantic name");
}

// Everything that can change between two frames, against a fresh result.
void a_kept_graph_equals_a_new_one()
{
    R5RenderGraphVulkanLayoutGeneration source = generation();
    source.resource_plan.buffers.push_back({"builtin.frame.data",
        "storage_buffer<R5FrameData>",
        R5RenderGraphBufferLifetime::External,
        R5RenderGraphBufferStorage, 0, 0});
    source.resource_plan.buffers.push_back({"cull.indirect",
        "draw_stream<opaque>", R5RenderGraphBufferLifetime::Transient,
        R5RenderGraphBufferStorage | R5RenderGraphBufferIndirect,
        20, 65'536});
    source.resource_plan.buffers.push_back({"cull.visibleCount",
        "storage_buffer<uint>", R5RenderGraphBufferLifetime::Transient,
        R5RenderGraphBufferStorage | R5RenderGraphBufferIndirect |
            R5RenderGraphBufferTransferDestination,
        4, 1});
    R5RenderGraphVulkanBufferResource indirect;
    indirect.source = "cull.indirect";
    indirect.size = 20U * 65'536U;
    indirect.buffers = {handle<VkBuffer>(80), handle<VkBuffer>(81)};
    source.buffers.push_back(std::move(indirect));
    R5RenderGraphVulkanBufferResource visible_count;
    visible_count.source = "cull.visibleCount";
    visible_count.size = 4;
    visible_count.buffers = {handle<VkBuffer>(86), handle<VkBuffer>(87)};
    source.buffers.push_back(std::move(visible_count));

    R5RenderGraphVulkanNodeLayouts cull_handles;
    cull_handles.node_id = "cull";
    cull_handles.pipeline = handle<VkPipelineLayout>(82);
    cull_handles.compute_pipeline = handle<VkPipeline>(83);
    cull_handles.frame_descriptors = {
        handle<VkDescriptorSet>(84), handle<VkDescriptorSet>(85)};
    source.nodes.push_back(cull_handles);
    source.vulkan_rendering_plan.compute_nodes.push_back({"cull",
        {R5ShaderStage::Compute, "cull.hlsl", "cs_cull", {std::byte{1}}}});
    R5RenderGraphNodeSynchronizationPlan cull_sync;
    cull_sync.node_id = "cull";
    cull_sync.buffer_barriers.push_back({"builtin.frame.data",
        VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_READ_BIT});
    cull_sync.buffer_barriers.push_back({"cull.indirect",
        VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT});
    cull_sync.buffer_barriers.push_back({"cull.visibleCount",
        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
            VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT});
    source.synchronization_plan.nodes.insert(
        source.synchronization_plan.nodes.begin(), std::move(cull_sync));
    source.vulkan_rendering_plan.nodes[0].operation =
        R5RenderGraphGraphicsOperation::DrawIndexedIndirect;
    source.vulkan_rendering_plan.nodes[0].work_source = "cull.indirect";
    source.vulkan_rendering_plan.nodes[0].work_count_source =
        "cull.visibleCount";
    source.synchronization_plan.nodes[1].buffer_barriers.push_back({
        "cull.indirect", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
        VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT});
    source.synchronization_plan.nodes[1].buffer_barriers.push_back({
        "cull.visibleCount", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
        VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT});

    std::array images = {
        R5RenderGraphExternalImage{"frame.frame", handle<VkImage>(60),
            handle<VkImageView>(61), VK_FORMAT_B8G8R8A8_SRGB},
        R5RenderGraphExternalImage{"builtin.frame.scene_color",
            handle<VkImage>(62), handle<VkImageView>(63),
            VK_FORMAT_R16G16B16A16_SFLOAT},
    };
    std::array buffers = {R5RenderGraphExternalBuffer{
        "builtin.frame.data", handle<VkBuffer>(90), 0, 256}};
    R5RenderGraphExecutionCache cache;
    std::string diagnostics;
    const auto check = [&](const char* change, std::uint32_t frame = 1) {
        R5RenderGraphFrameExecution fresh;
        require(resolve_r5_render_graph_frame_execution(source, frame, images, buffers, fresh,
                    diagnostics), diagnostics);
        for (int time = 0; time != 2; ++time)
        {
            const R5RenderGraphFrameExecution* const kept =
                cache.resolve(source, frame, images, buffers, diagnostics);
            require(kept && *kept == fresh, std::string("a kept graph is old after a change of ") + change);
        }
    };
    check("nothing");
    buffers[0].offset = 512;
    buffers[0].size = 1024;
    check("the place of a buffer");
    buffers[0].buffer = handle<VkBuffer>(91);
    check("a buffer");
    images[0].image = handle<VkImage>(64);
    images[0].view = handle<VkImageView>(65);
    check("an image");
    source.nodes.back().compute_pipeline = handle<VkPipeline>(92);
    ++source.pipeline_reloads;
    check("a pipeline");
    source.vulkan_rendering_plan.nodes[0].render_area.extent = {640, 360};
    ++source.generation;
    check("the graph");
    check("the frame slot", 0);

    // It really keeps the graph: a change without a new number is not seen.
    source.vulkan_rendering_plan.nodes[0].render_area.extent = {320, 180};
    require(cache.resolve(source, 0, images, buffers, diagnostics)->nodes[0].render_area.extent.width == 640,
        "the graph is resolved again");
    buffers[0].buffer = VK_NULL_HANDLE;
    require(!cache.resolve(source, 0, images, buffers, diagnostics) && !diagnostics.empty(),
        "a missing buffer is accepted");
}

void resolves_compute_steps_and_named_buffer_barriers()
{
    R5RenderGraphVulkanLayoutGeneration source = generation();
    source.resource_plan.buffers.push_back({"builtin.frame.data",
        "storage_buffer<R5FrameData>",
        R5RenderGraphBufferLifetime::External,
        R5RenderGraphBufferStorage, 0, 0});
    source.resource_plan.buffers.push_back({"cull.indirect",
        "draw_stream<opaque>", R5RenderGraphBufferLifetime::Transient,
        R5RenderGraphBufferStorage | R5RenderGraphBufferIndirect,
        20, 65'536});
    source.resource_plan.buffers.push_back({"cull.visibleCount",
        "storage_buffer<uint>", R5RenderGraphBufferLifetime::Transient,
        R5RenderGraphBufferStorage | R5RenderGraphBufferIndirect |
            R5RenderGraphBufferTransferDestination,
        4, 1});
    R5RenderGraphVulkanBufferResource indirect;
    indirect.source = "cull.indirect";
    indirect.size = 20U * 65'536U;
    indirect.buffers = {handle<VkBuffer>(80), handle<VkBuffer>(81)};
    source.buffers.push_back(std::move(indirect));
    R5RenderGraphVulkanBufferResource visible_count;
    visible_count.source = "cull.visibleCount";
    visible_count.size = 4;
    visible_count.buffers = {handle<VkBuffer>(86), handle<VkBuffer>(87)};
    source.buffers.push_back(std::move(visible_count));

    R5RenderGraphVulkanNodeLayouts cull_handles;
    cull_handles.node_id = "cull";
    cull_handles.pipeline = handle<VkPipelineLayout>(82);
    cull_handles.compute_pipeline = handle<VkPipeline>(83);
    cull_handles.frame_descriptors = {
        handle<VkDescriptorSet>(84), handle<VkDescriptorSet>(85)};
    source.nodes.push_back(cull_handles);
    source.vulkan_rendering_plan.compute_nodes.push_back({"cull",
        {R5ShaderStage::Compute, "cull.hlsl", "cs_cull", {std::byte{1}}}});
    R5RenderGraphNodeSynchronizationPlan cull_sync;
    cull_sync.node_id = "cull";
    cull_sync.buffer_barriers.push_back({"builtin.frame.data",
        VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_READ_BIT});
    cull_sync.buffer_barriers.push_back({"cull.indirect",
        VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT});
    cull_sync.buffer_barriers.push_back({"cull.visibleCount",
        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
            VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT});
    source.synchronization_plan.nodes.insert(
        source.synchronization_plan.nodes.begin(), std::move(cull_sync));
    source.vulkan_rendering_plan.nodes[0].operation =
        R5RenderGraphGraphicsOperation::DrawIndexedIndirect;
    source.vulkan_rendering_plan.nodes[0].work_source = "cull.indirect";
    source.vulkan_rendering_plan.nodes[0].work_count_source =
        "cull.visibleCount";
    source.synchronization_plan.nodes[1].buffer_barriers.push_back({
        "cull.indirect", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
        VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT});
    source.synchronization_plan.nodes[1].buffer_barriers.push_back({
        "cull.visibleCount", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
        VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT});

    const std::array images = {
        R5RenderGraphExternalImage{"frame.frame", handle<VkImage>(60),
            handle<VkImageView>(61), VK_FORMAT_B8G8R8A8_SRGB},
        R5RenderGraphExternalImage{"builtin.frame.scene_color",
            handle<VkImage>(62), handle<VkImageView>(63),
            VK_FORMAT_R16G16B16A16_SFLOAT},
    };
    const std::array buffers = {R5RenderGraphExternalBuffer{
        "builtin.frame.data", handle<VkBuffer>(90), 0, 256}};
    R5RenderGraphFrameExecution execution;
    std::string diagnostics;
    require(resolve_r5_render_graph_frame_execution(source, 1, images,
                buffers, execution, diagnostics), diagnostics);
    require(execution.compute_nodes.size() == 1 &&
            execution.steps.size() == 2 &&
            execution.steps[0] == R5RenderGraphFrameStep{
                R5RenderGraphFrameStepKind::Compute, 0} &&
            execution.steps[1] == R5RenderGraphFrameStep{
                R5RenderGraphFrameStepKind::Graphics, 0} &&
            execution.compute_nodes[0].pipeline == handle<VkPipeline>(83) &&
            execution.compute_nodes[0].buffer_clears.size() == 1 &&
            execution.compute_nodes[0].buffer_clears[0].buffer ==
                handle<VkBuffer>(87) &&
            execution.compute_nodes[0].buffer_clears[0].size == 4 &&
            execution.compute_nodes[0].buffer_barriers[0].buffer ==
                handle<VkBuffer>(90) &&
            execution.compute_nodes[0].buffer_barriers[1].buffer ==
                handle<VkBuffer>(81) &&
            execution.compute_nodes[0].buffer_barriers[2].buffer ==
                handle<VkBuffer>(87) &&
            execution.nodes[0].indirect_buffer == handle<VkBuffer>(81) &&
            execution.nodes[0].indirect_count_buffer ==
                handle<VkBuffer>(87) &&
            execution.nodes[0].indirect_max_draw_count == 65'536,
        "compute execution did not preserve graph order or named buffers");

    // The commands of a draw without an index buffer are smaller.
    source.vulkan_rendering_plan.nodes[0].operation =
        R5RenderGraphGraphicsOperation::DrawIndirect;
    require(!resolve_r5_render_graph_frame_execution(source, 1, images,
                buffers, execution, diagnostics) &&
            diagnostics.find("command stride") != std::string::npos,
        "a stream of indexed draws was accepted for draws without indices");
}

void maps_external_buffers_to_a_new_generations_frame_descriptors()
{
    R5RenderGraphVulkanLayoutGeneration source = generation();
    source.resource_plan.buffer_descriptors = {
        {"", "builtin.frame.data", 5,
            R5SpirvDescriptorKind::StorageBuffer, 0},
        {"", "builtin.scene.draws", 6,
            R5SpirvDescriptorKind::StorageBuffer, 0},
        {"cull", "cull.indirect", 0,
            R5SpirvDescriptorKind::StorageBuffer, 2},
    };
    const std::array external_buffers = {
        R5RenderGraphExternalBuffer{"builtin.frame.data",
            handle<VkBuffer>(90), 64, 256},
        R5RenderGraphExternalBuffer{"builtin.scene.draws",
            handle<VkBuffer>(91), 320, 1024},
    };

    const auto writes =
        build_r5_render_graph_external_buffer_descriptor_writes(
            source, 1, external_buffers);

    require(writes.size() == 2,
        "external scene buffers did not map to descriptor writes");
    require(writes[0].descriptor_set == 0 &&
            writes[0].frame_index == 1 && writes[0].node_id.empty() &&
            writes[0].binding == 5 &&
            writes[0].kind == R5SpirvDescriptorKind::StorageBuffer &&
            writes[0].buffer.buffer == handle<VkBuffer>(90) &&
            writes[0].buffer.offset == 64 &&
            writes[0].buffer.range == 256,
        "frame-data descriptor write lost its generation ABI or buffer slice");
    require(writes[1].descriptor_set == 0 &&
            writes[1].frame_index == 1 && writes[1].node_id.empty() &&
            writes[1].binding == 6 &&
            writes[1].buffer.buffer == handle<VkBuffer>(91) &&
            writes[1].buffer.offset == 320 &&
            writes[1].buffer.range == 1024,
        "draw descriptor write lost its generation ABI or buffer slice");
}

void synchronizes_transfer_clears_before_compute_access()
{
    const R5RenderGraphFrameBufferClear clear = {
        "gameplay_cull.visibleDrawCount", handle<VkBuffer>(87), 16, 4, 0};
    const R5RenderGraphFrameBufferBarrier barrier =
        r5_render_graph_clear_to_compute_barrier(clear);

    require(barrier.source == clear.source &&
            barrier.buffer == clear.buffer && barrier.offset == clear.offset &&
            barrier.size == clear.size &&
            barrier.source_stage_mask ==
                VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT &&
            barrier.source_access_mask == VK_ACCESS_2_TRANSFER_WRITE_BIT &&
            barrier.destination_stage_mask ==
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
            barrier.destination_access_mask ==
                (VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT),
        "buffer clear did not produce a transfer-to-compute dependency");
}

void invalid_frame_preserves_previous_execution()
{
    const R5RenderGraphVulkanLayoutGeneration source = generation();
    R5RenderGraphFrameExecution execution;
    execution.nodes.push_back({.node_id = "retained"});
    const R5RenderGraphFrameExecution retained = execution;
    std::string diagnostics;
    require(!resolve_r5_render_graph_frame_execution(source, 2,
                std::array{R5RenderGraphExternalImage{"frame.frame",
                    handle<VkImage>(60), handle<VkImageView>(61),
                    VK_FORMAT_B8G8R8A8_SRGB}},
                {}, execution, diagnostics) &&
            execution == retained,
        "failed frame resolution replaced the previous execution");
}
} // namespace r5_render_graph_execution_tests

int R5RenderGraphExecutionTests(int, char**)
{
    using namespace r5_render_graph_execution_tests;

    resolves_a_complete_frame_in_graph_order();
    resolves_compressed_external_sampled_images();
    resolves_compute_steps_and_named_buffer_barriers();
    a_kept_graph_equals_a_new_one();
    maps_external_buffers_to_a_new_generations_frame_descriptors();
    synchronizes_transfer_clears_before_compute_access();
    specialized_ui_nodes_resolve_without_generic_pipeline_handles();
    invalid_frame_preserves_previous_execution();
    return EXIT_SUCCESS;
}
