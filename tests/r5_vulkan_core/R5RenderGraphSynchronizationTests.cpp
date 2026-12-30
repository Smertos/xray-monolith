#include "R5RenderGraphSynchronization.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace r5_render_graph_synchronization_tests
{
using namespace xray::render::r5;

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
            initialize.source_stage_mask == VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT &&
            initialize.source_access_mask ==
                (VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT) &&
            initialize.destination_stage_mask ==
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT &&
            initialize.destination_access_mask ==
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT &&
            initialize.old_layout == VK_IMAGE_LAYOUT_UNDEFINED &&
            initialize.new_layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        "transient scene initialization barrier changed");
    require(plan.nodes[0].memory_reuse == R5RenderGraphMemoryReusePlan{
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT} &&
            plan.nodes[1].memory_reuse == R5RenderGraphMemoryReusePlan{},
        "only the first use of a transient must wait for all writes to its memory");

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

void initialized_external_sampled_images_need_no_first_read_barrier()
{
    BootstrapGraph graph = bootstrap_graph();
    R5RenderGraphInput environment;
    environment.name = "environment";
    environment.source = "builtin.environment";
    environment.type = "image2d<environment>";
    environment.access = "read";
    environment.binding = binding("sampled_image", {"fragment"});
    graph.description.nodes[1].inputs.push_back(std::move(environment));
    graph.resources.images.push_back({"builtin.environment",
        "image2d<environment>", R5RenderGraphImageFormat::ExternalSampled,
        R5RenderGraphImageLifetime::External, R5RenderGraphImageSampled});

    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics),
        diagnostics);
    require(plan.nodes.size() == 2 &&
            plan.nodes[1].image_barriers.size() == 2 &&
            std::ranges::none_of(plan.nodes[1].image_barriers,
                [](const R5RenderGraphImageBarrierPlan& barrier)
                { return barrier.source == "builtin.environment"; }),
        "an initialized external sampled image gained a redundant first-read barrier");
}

void depth_producers_synchronize_with_read_only_depth_consumers()
{
    BootstrapGraph graph = bootstrap_graph();
    R5RenderGraphOutput depth;
    depth.name = "depth";
    depth.type = "image2d<depth>";
    depth.extent = "frame";
    depth.lifetime = "transient";
    depth.binding = binding("depth_attachment");
    depth.binding->load_operation = "clear";
    depth.binding->store_operation = "store";
    graph.description.nodes[0].outputs.push_back(std::move(depth));

    R5RenderGraphInput read_depth;
    read_depth.name = "sceneDepth";
    read_depth.source = "scene.depth";
    read_depth.type = "image2d<depth>";
    read_depth.access = "read";
    read_depth.binding = binding("depth_attachment");
    read_depth.binding->load_operation = "load";
    read_depth.binding->store_operation = "store";
    graph.description.nodes[1].inputs.push_back(std::move(read_depth));
    graph.resources.images.push_back({"scene.depth", "image2d<depth>",
        R5RenderGraphImageFormat::D32Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageDepthAttachment});

    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics), diagnostics);
    const auto found = std::ranges::find(plan.nodes[1].image_barriers,
        std::string_view("scene.depth"), &R5RenderGraphImageBarrierPlan::source);
    require(found != plan.nodes[1].image_barriers.end() &&
            found->source_stage_mask ==
                (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT) &&
            found->source_access_mask ==
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT &&
            found->destination_stage_mask ==
                (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT) &&
            found->destination_access_mask ==
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT &&
            found->old_layout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL &&
            found->new_layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL,
        "depth write did not synchronize to a read-only depth attachment");
}

void depth_write_history_survives_sampled_reads_before_layout_transition()
{
    BootstrapGraph graph = bootstrap_graph();
    R5RenderGraphOutput depth;
    depth.name = "depth";
    depth.type = "image2d<depth>";
    depth.extent = "frame";
    depth.lifetime = "transient";
    depth.binding = binding("depth_attachment");
    graph.description.nodes[0].outputs.push_back(std::move(depth));

    R5RenderGraphInput sampled_depth;
    sampled_depth.name = "sampledDepth";
    sampled_depth.source = "scene.depth";
    sampled_depth.type = "image2d<depth>";
    sampled_depth.access = "read";
    sampled_depth.binding = binding("sampled_image", {"fragment"});
    graph.description.nodes[1].inputs.push_back(std::move(sampled_depth));

    R5RenderGraphNode rain;
    rain.id = "rain";
    rain.kind = R5RenderGraphNodeKind::Graphics;
    R5RenderGraphInput read_depth;
    read_depth.name = "sceneDepth";
    read_depth.source = "scene.depth";
    read_depth.type = "image2d<depth>";
    read_depth.access = "read_write";
    read_depth.binding = binding("depth_attachment");
    rain.inputs.push_back(std::move(read_depth));
    graph.description.nodes.push_back(std::move(rain));
    graph.compiled.nodes.push_back({"rain", {}, 2, {0, 1}});
    graph.resources.images.push_back({"scene.depth", "image2d<depth>",
        R5RenderGraphImageFormat::D32Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageDepthAttachment | R5RenderGraphImageSampled});

    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics), diagnostics);
    const auto found = std::ranges::find(plan.nodes[2].image_barriers,
        std::string_view("scene.depth"), &R5RenderGraphImageBarrierPlan::source);
    require(found != plan.nodes[2].image_barriers.end() &&
            (found->source_stage_mask &
                VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT) != 0 &&
            (found->source_stage_mask &
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT) != 0 &&
            (found->source_access_mask &
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT) != 0 &&
            (found->source_access_mask &
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT) != 0 &&
            found->old_layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL &&
            found->new_layout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
        "sampled depth lost its last attachment write before a later layout transition");
}

void in_place_color_and_shared_depth_lower_to_one_barrier_each()
{
    BootstrapGraph graph = bootstrap_graph();
    R5RenderGraphOutput depth;
    depth.name = "depth";
    depth.type = "image2d<depth>";
    depth.binding = binding("depth_attachment");
    graph.description.nodes[0].outputs.push_back(std::move(depth));
    R5RenderGraphNode blend;
    blend.id = "blend";
    blend.kind = R5RenderGraphNodeKind::Graphics;
    blend.inputs = {
        {"sceneColor", "scene.color", "image2d<scene_color>", "read_write",
            binding("color_attachment", {"fragment"})},
        {"sceneDepth", "scene.depth", "image2d<depth>", "read",
            binding("depth_attachment")},
        {"depthTexture", "scene.depth", "image2d<depth>", "read",
            binding("sampled_image", {"fragment"})},
    };
    graph.description.nodes.push_back(blend);
    graph.compiled.nodes = {{"scene", {}, 0, {}}, {"blend", {}, 2, {0}},
        {"compose", {}, 1, {1}}};
    graph.resources.images.push_back({"scene.depth", "image2d<depth>",
        R5RenderGraphImageFormat::D32Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageDepthAttachment | R5RenderGraphImageSampled});

    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics), diagnostics);
    require(plan.nodes[1].image_barriers.size() == 2,
        "a blended pass must synchronize its color target and its depth once");
    const auto& color = plan.nodes[1].image_barriers[0];
    require(color.source == "scene.color" &&
            color.source_access_mask == VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT &&
            color.destination_stage_mask ==
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT &&
            color.destination_access_mask ==
                (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT) &&
            color.old_layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
            color.new_layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        "in-place blending did not wait for the previous color write");
    const auto& shared = plan.nodes[1].image_barriers[1];
    require(shared.source == "scene.depth" &&
            shared.destination_access_mask ==
                (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT) &&
            (shared.destination_stage_mask &
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT) != 0 &&
            (shared.destination_stage_mask &
                VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT) != 0 &&
            shared.new_layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL,
        "depth that is tested and sampled by one node needs one shared layout");
    const auto sampled = std::ranges::find(plan.nodes[2].image_barriers,
        std::string_view("scene.color"), &R5RenderGraphImageBarrierPlan::source);
    require(sampled != plan.nodes[2].image_barriers.end() &&
            (sampled->source_access_mask &
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT) != 0 &&
            sampled->new_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        "a later reader did not wait for the in-place write");

    graph.description.nodes[2].inputs[0].access = "read";
    require(!build_r5_render_graph_synchronization_plan(graph.description,
                graph.compiled, graph.resources, plan, diagnostics) &&
            diagnostics.find("read_write") != std::string::npos,
        "a color attachment input must not claim read-only access");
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

void counted_indirect_work_synchronizes_clear_compute_and_draw()
{
    R5RenderGraphDescription description;
    R5RenderGraphNode cull;
    cull.id = "cull";
    cull.kind = R5RenderGraphNodeKind::Compute;
    R5RenderGraphOutput commands;
    commands.name = "indirect";
    commands.type = "draw_stream<opaque>";
    commands.binding = binding("storage_buffer", {"compute"});
    cull.outputs.push_back(std::move(commands));
    R5RenderGraphOutput count;
    count.name = "visibleCount";
    count.type = "storage_buffer<uint>";
    count.binding = binding("storage_buffer", {"compute"});
    cull.outputs.push_back(std::move(count));
    description.nodes.push_back(std::move(cull));

    R5RenderGraphNode draw;
    draw.id = "draw";
    draw.kind = R5RenderGraphNodeKind::Graphics;
    draw.work = R5RenderGraphWork{"cull.indirect", "draw_stream<opaque>",
        "draw_indexed_indirect", "cull.visibleCount"};
    description.nodes.push_back(std::move(draw));

    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"cull", {}, 0, {}});
    compiled.nodes.push_back({"draw", {}, 1, {0}});
    R5RenderGraphResourcePlan resources;
    resources.buffers.push_back({"cull.indirect", "draw_stream<opaque>",
        R5RenderGraphBufferLifetime::Transient,
        R5RenderGraphBufferStorage | R5RenderGraphBufferIndirect, 20, 65'536});
    resources.buffers.push_back({"cull.visibleCount", "storage_buffer<uint>",
        R5RenderGraphBufferLifetime::Transient,
        R5RenderGraphBufferStorage | R5RenderGraphBufferIndirect |
            R5RenderGraphBufferTransferDestination,
        4, 1});

    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(
                description, compiled, resources, plan, diagnostics),
        diagnostics);
    require(plan.nodes.size() == 2 &&
            plan.nodes[0].buffer_barriers.size() == 2 &&
            plan.nodes[1].buffer_barriers.size() == 2,
        "counted indirect work did not retain both stream hazards");
    const auto count_write = std::ranges::find(plan.nodes[0].buffer_barriers,
        std::string_view("cull.visibleCount"), &R5RenderGraphBufferBarrierPlan::source);
    const auto count_read = std::ranges::find(plan.nodes[1].buffer_barriers,
        std::string_view("cull.visibleCount"), &R5RenderGraphBufferBarrierPlan::source);
    require(count_write != plan.nodes[0].buffer_barriers.end() &&
            count_write->source_stage_mask == VK_PIPELINE_STAGE_2_TRANSFER_BIT &&
            count_write->source_access_mask == VK_ACCESS_2_TRANSFER_WRITE_BIT &&
            count_write->destination_stage_mask ==
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
            count_write->destination_access_mask ==
                (VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT),
        "counter clear did not synchronize with atomic compaction");
    require(count_read != plan.nodes[1].buffer_barriers.end() &&
            count_read->source_stage_mask ==
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
            count_read->source_access_mask ==
                (VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT) &&
            count_read->destination_stage_mask ==
                VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT &&
            count_read->destination_access_mask ==
                VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT,
        "atomic count did not synchronize with indirect-count consumption");
}

void persistent_compute_state_synchronizes_previous_frame_writes()
{
    R5RenderGraphDescription description;
    R5RenderGraphNode simulate;
    simulate.id = "rain_simulate";
    simulate.kind = R5RenderGraphNodeKind::Compute;
    R5RenderGraphOutput drops;
    drops.name = "drops";
    drops.type = "storage_buffer<R5RainDropRecord>";
    drops.lifetime = "persistent";
    drops.binding = binding("storage_buffer", {"compute"});
    simulate.outputs.push_back(std::move(drops));
    description.nodes.push_back(std::move(simulate));
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"rain_simulate", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.buffers.push_back({"rain_simulate.drops",
        "storage_buffer<R5RainDropRecord>",
        R5RenderGraphBufferLifetime::Persistent,
        R5RenderGraphBufferStorage, 80, 2500});

    R5RenderGraphSynchronizationPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_synchronization_plan(
                description, compiled, resources, plan, diagnostics),
        diagnostics);
    require(plan.nodes.size() == 1 &&
            plan.nodes[0].buffer_barriers.size() == 1,
        "persistent rain state did not retain its cross-frame hazard");
    const auto& barrier = plan.nodes[0].buffer_barriers[0];
    require(barrier.source == "rain_simulate.drops" &&
            barrier.source_stage_mask ==
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT &&
            barrier.source_access_mask ==
                (VK_ACCESS_2_MEMORY_READ_BIT |
                    VK_ACCESS_2_MEMORY_WRITE_BIT) &&
            barrier.destination_stage_mask ==
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
            barrier.destination_access_mask ==
                (VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT),
        "persistent rain state did not synchronize frame wrap to compute read-write");
}
} // namespace r5_render_graph_synchronization_tests

int R5RenderGraphSynchronizationTests(int, char**)
{
    using namespace r5_render_graph_synchronization_tests;

    bootstrap_graph_lowers_complete_image_hazards();
    sampled_images_reject_write_access();
    initialized_external_sampled_images_need_no_first_read_barrier();
    depth_producers_synchronize_with_read_only_depth_consumers();
    depth_write_history_survives_sampled_reads_before_layout_transition();
    in_place_color_and_shared_depth_lower_to_one_barrier_each();
    storage_images_follow_compute_access_contracts();
    counted_indirect_work_synchronizes_clear_compute_and_draw();
    persistent_compute_state_synchronizes_previous_frame_writes();
    return EXIT_SUCCESS;
}
