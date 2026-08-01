#include "R5RenderGraphSynchronization.h"

#include <cstdlib>
#include <iostream>
#include <string>

using namespace xray::render::r5;

namespace
{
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

R5RenderGraphBinding binding(std::string resource_class,
    std::vector<std::string> visibility = {})
{
    R5RenderGraphBinding result;
    result.resource_class = std::move(resource_class);
    result.visibility = std::move(visibility);
    return result;
}

struct BootstrapGraph
{
    R5RenderGraphDescription description;
    R5CompiledRenderGraph compiled;
    R5RenderGraphResourcePlan resources;
};

BootstrapGraph bootstrap_graph()
{
    BootstrapGraph graph;

    R5RenderGraphNode scene;
    scene.id = "scene";
    scene.kind = R5RenderGraphNodeKind::Graphics;
    R5RenderGraphOutput scene_color;
    scene_color.name = "color";
    scene_color.type = "image2d<scene_color>";
    scene_color.extent = "frame";
    scene_color.lifetime = "transient";
    scene_color.binding = binding("color_attachment", {"fragment"});
    scene.outputs.push_back(std::move(scene_color));
    graph.description.nodes.push_back(std::move(scene));

    R5RenderGraphNode compose;
    compose.id = "compose";
    compose.kind = R5RenderGraphNodeKind::Graphics;
    R5RenderGraphInput sampled;
    sampled.name = "scene";
    sampled.source = "scene.color";
    sampled.type = "image2d<scene_color>";
    sampled.access = "read";
    sampled.binding = binding("sampled_image", {"fragment"});
    compose.inputs.push_back(std::move(sampled));
    R5RenderGraphOutput frame;
    frame.name = "frame";
    frame.type = std::string(R5PresentFrameType);
    frame.extent = "swapchain";
    frame.lifetime = "external";
    frame.binding = binding("color_attachment", {"fragment"});
    compose.outputs.push_back(std::move(frame));
    graph.description.nodes.push_back(std::move(compose));

    graph.compiled.nodes.push_back({"scene", {}, 0, {}});
    graph.compiled.nodes.push_back({"compose", {}, 1, {0}});
    graph.compiled.frame_source = "compose.frame";
    graph.compiled.frame_type = std::string(R5PresentFrameType);

    graph.resources.images.push_back({"scene.color",
        "image2d<scene_color>", R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment | R5RenderGraphImageSampled});
    graph.resources.images.push_back({"compose.frame",
        std::string(R5PresentFrameType),
        R5RenderGraphImageFormat::ExternalPresent,
        R5RenderGraphImageLifetime::External,
        R5RenderGraphImageColorAttachment});
    return graph;
}

void bootstrap_graph_lowers_complete_image_hazards()
{
    BootstrapGraph graph = bootstrap_graph();
    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics),
        diagnostics);
    require(plan.nodes.size() == 2 && plan.nodes[0].node_id == "scene" &&
            plan.nodes[1].node_id == "compose",
        "synchronization plan did not retain deterministic node order");
    require(plan.nodes[0].image_barriers.size() == 1,
        "scene producer must initialize its transient color image");
    const auto& initialize = plan.nodes[0].image_barriers[0];
    require(initialize.source == "scene.color" &&
            initialize.source_stage_mask == VK_PIPELINE_STAGE_2_NONE &&
            initialize.source_access_mask == VK_ACCESS_2_NONE &&
            initialize.destination_stage_mask ==
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT &&
            initialize.destination_access_mask ==
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT &&
            initialize.old_layout == VK_IMAGE_LAYOUT_UNDEFINED &&
            initialize.new_layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        "transient scene initialization barrier changed");

    require(plan.nodes[1].image_barriers.size() == 2 &&
            plan.nodes[1].image_barriers[0].source == "compose.frame" &&
            plan.nodes[1].image_barriers[1].source == "scene.color",
        "compose barriers must be deterministic by symbolic resource name");
    const auto& consume = plan.nodes[1].image_barriers[1];
    require(consume.source_stage_mask ==
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT &&
            consume.source_access_mask == VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT &&
            consume.destination_stage_mask ==
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT &&
            consume.destination_access_mask == VK_ACCESS_2_SHADER_SAMPLED_READ_BIT &&
            consume.old_layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
            consume.new_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        "producer-to-sampled-consumer barrier changed");
    const auto& present_attachment = plan.nodes[1].image_barriers[0];
    require(present_attachment.old_layout == VK_IMAGE_LAYOUT_UNDEFINED &&
            present_attachment.new_layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        "discarded present image did not become a color attachment");
    require(plan.final_image_barriers.size() == 1 &&
            plan.final_image_barriers[0].source == "compose.frame" &&
            plan.final_image_barriers[0].old_layout ==
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
            plan.final_image_barriers[0].new_layout ==
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        "final frame did not return to present layout");
}

void sampled_images_reject_write_access()
{
    BootstrapGraph graph = bootstrap_graph();
    graph.description.nodes[1].inputs[0].access = "write";
    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(!build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics) &&
            diagnostics.find("sampled image") != std::string::npos,
        "sampled-image write access was accepted");
}

void storage_images_follow_compute_access_contracts()
{
    BootstrapGraph graph = bootstrap_graph();
    R5RenderGraphNode& compute = graph.description.nodes[1];
    compute.kind = R5RenderGraphNodeKind::Compute;
    compute.inputs[0].access = "read_write";
    compute.inputs[0].binding = binding("storage_image", {"compute"});
    compute.outputs.clear();
    graph.resources.images.pop_back();

    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics),
        diagnostics);
    require(plan.nodes.size() == 2 &&
            plan.nodes[1].image_barriers.size() == 1,
        "compute storage-image use did not produce one hazard barrier");
    const auto& use = plan.nodes[1].image_barriers[0];
    require(use.destination_stage_mask ==
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
            use.destination_access_mask ==
                (VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT) &&
            use.new_layout == VK_IMAGE_LAYOUT_GENERAL,
        "compute storage-image access did not lower to synchronization2");
}
} // namespace

int main()
{
    bootstrap_graph_lowers_complete_image_hazards();
    sampled_images_reject_write_access();
    storage_images_follow_compute_access_contracts();
    return EXIT_SUCCESS;
}
