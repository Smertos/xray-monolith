#include "R5RenderGraphExecution.h"

#include <cstdlib>
#include <iostream>
#include <string>

using namespace xray::render::r5;

namespace
{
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
                source, 1, external_images, execution, diagnostics),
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
                source, 1, external_images, execution, diagnostics),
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
                execution, diagnostics) &&
            execution == retained,
        "failed frame resolution replaced the previous execution");
}
} // namespace

int main()
{
    resolves_a_complete_frame_in_graph_order();
    specialized_ui_nodes_resolve_without_generic_pipeline_handles();
    invalid_frame_preserves_previous_execution();
    return EXIT_SUCCESS;
}
