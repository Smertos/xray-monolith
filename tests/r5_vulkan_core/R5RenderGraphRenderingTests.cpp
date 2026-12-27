#include "R5RenderGraphRendering.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace r5_render_graph_rendering_tests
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

R5RenderGraphNode graphics_node(
    std::string id, std::string output_name, std::string output_type,
    std::string lifetime)
{
    R5RenderGraphNode node;
    node.id = std::move(id);
    node.kind = R5RenderGraphNodeKind::Graphics;
    node.program.emplace();
    node.program->vertex = {"r5/tests/fullscreen.hlsl", "vs_main"};
    node.program->fragment = {"r5/tests/fullscreen.hlsl", "ps_main"};
    R5RenderGraphOutput output;
    output.name = std::move(output_name);
    output.type = std::move(output_type);
    output.extent = output.type == R5PresentFrameType ? "swapchain" : "frame";
    output.lifetime = std::move(lifetime);
    output.binding.emplace();
    output.binding->resource_class = "color_attachment";
    output.binding->visibility = {"fragment"};
    output.binding->location = 0;
    output.binding->load_operation = "discard";
    output.binding->store_operation = "store";
    node.outputs.push_back(std::move(output));
    node.pipeline.emplace();
    node.pipeline->topology = "triangle_list";
    node.pipeline->cull = "none";
    node.pipeline->depth_test = "disabled";
    node.pipeline->depth_write = false;
    node.pipeline->blend = false;
    return node;
}

R5RenderGraphShaderArtifact artifact(std::string node_id)
{
    R5RenderGraphShaderArtifact result;
    result.node_id = std::move(node_id);
    R5RenderGraphShaderStageArtifact fragment;
    fragment.stage = R5ShaderStage::Fragment;
    fragment.source_identity = "r5/tests/fullscreen.hlsl";
    fragment.entry_point = "ps_main";
    fragment.spirv = {std::byte{0x03}, std::byte{0x02},
        std::byte{0x23}, std::byte{0x07}};
    result.stages.push_back(std::move(fragment));
    R5RenderGraphShaderStageArtifact vertex;
    vertex.stage = R5ShaderStage::Vertex;
    vertex.source_identity = "r5/tests/fullscreen.hlsl";
    vertex.entry_point = "vs_main";
    vertex.spirv = {std::byte{0x03}, std::byte{0x02},
        std::byte{0x23}, std::byte{0x07}};
    result.stages.push_back(std::move(vertex));
    return result;
}

R5RenderGraphNode ui_node()
{
    R5RenderGraphNode node = graphics_node("main_ui", "color",
        "image2d<scene_color>", "transient");
    node.program.reset();
    node.pipeline.reset();
    node.outputs[0].binding->load_operation = "clear";
    node.work = R5RenderGraphWork{"builtin.draw_stream.ui",
        "draw_stream<ui>", "draw_ui"};
    return node;
}

void graphics_nodes_lower_complete_dynamic_rendering_contracts()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(graphics_node("scene", "color",
        "image2d<scene_color>", "transient"));
    description.nodes.push_back(graphics_node("compose", "frame",
        std::string(R5PresentFrameType), "external"));
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"scene", {}, 0, {}});
    compiled.nodes.push_back({"compose", {}, 1, {0}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"scene.color", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    resources.images.push_back({"compose.frame",
        std::string(R5PresentFrameType),
        R5RenderGraphImageFormat::ExternalPresent,
        R5RenderGraphImageLifetime::External,
        R5RenderGraphImageColorAttachment});
    std::vector<R5RenderGraphShaderArtifact> artifacts;
    artifacts.push_back(artifact("compose"));
    artifacts.push_back(artifact("scene"));

    R5RenderGraphRenderingPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_rendering_plan(description, compiled,
                resources, artifacts, plan, diagnostics),
        diagnostics);
    require(plan.nodes.size() == 2 && plan.nodes[0].node_id == "scene" &&
            plan.nodes[1].node_id == "compose",
        "rendering nodes did not retain compiled graph order");
    const auto& scene = plan.nodes[0];
    require(scene.stages.size() == 2 &&
            scene.stages[0].stage == R5ShaderStage::Vertex &&
            scene.stages[0].entry_point == "vs_main" &&
            scene.stages[1].stage == R5ShaderStage::Fragment &&
            scene.stages[1].entry_point == "ps_main" &&
            scene.stages[0].spirv.size() == 4,
        "graphics shader stages were not retained in pipeline order");
    require(scene.color_attachments.size() == 1 &&
            scene.color_attachments[0].source == "scene.color" &&
            scene.color_attachments[0].location == 0 &&
            scene.color_attachments[0].format ==
                R5RenderGraphImageFormat::Rgba16Float &&
            scene.color_attachments[0].load_operation ==
                VK_ATTACHMENT_LOAD_OP_DONT_CARE &&
            scene.color_attachments[0].store_operation ==
                VK_ATTACHMENT_STORE_OP_STORE &&
            scene.color_attachments[0].layout ==
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        "scene color attachment contract changed");
    require(scene.topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST &&
            scene.cull_mode == VK_CULL_MODE_NONE &&
            scene.front_face == VK_FRONT_FACE_COUNTER_CLOCKWISE &&
            !scene.depth_test_enable && !scene.depth_write_enable &&
            scene.depth_compare_operation == VK_COMPARE_OP_ALWAYS &&
            !scene.blend_enable &&
            scene.samples == VK_SAMPLE_COUNT_1_BIT,
        "bootstrap pipeline compatibility state changed");
    require(plan.nodes[1].color_attachments[0].format ==
            R5RenderGraphImageFormat::ExternalPresent,
        "compose attachment lost its external-present format identity");
}

void clockwise_front_faces_lower_to_vulkan_state()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(graphics_node("scene", "color",
        "image2d<scene_color>", "transient"));
    description.nodes[0].pipeline->cull = "back";
    description.nodes[0].pipeline->front_face = "clockwise";
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"scene", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"scene.color", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    const std::vector<R5RenderGraphShaderArtifact> artifacts = {
        artifact("scene")};
    R5RenderGraphRenderingPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_rendering_plan(description, compiled,
                resources, artifacts, plan, diagnostics),
        diagnostics);
    require(plan.nodes.size() == 1 &&
            plan.nodes[0].front_face == VK_FRONT_FACE_CLOCKWISE,
        "clockwise graph winding did not reach Vulkan pipeline state");
}

void vulkan_resolution_uses_current_extent_and_present_format()
{
    R5RenderGraphRenderingPlan plan;
    R5RenderGraphGraphicsNodePlan scene;
    scene.node_id = "scene";
    scene.color_attachments.push_back({"scene.color", 0,
        R5RenderGraphImageFormat::Rgba16Float,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
    plan.nodes.push_back(scene);
    R5RenderGraphGraphicsNodePlan compose;
    compose.node_id = "compose";
    compose.color_attachments.push_back({"compose.frame", 0,
        R5RenderGraphImageFormat::ExternalPresent,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
    plan.nodes.push_back(compose);

    R5RenderGraphVulkanRenderingPlan resolved;
    std::string diagnostics;
    require(resolve_r5_render_graph_vulkan_rendering_plan(plan,
                {1920, 1080}, VK_FORMAT_B8G8R8A8_SRGB,
                resolved, diagnostics),
        diagnostics);
    require(resolved.nodes.size() == 2 &&
            resolved.nodes[0].render_area.offset.x == 0 &&
            resolved.nodes[0].render_area.offset.y == 0 &&
            resolved.nodes[0].render_area.extent.width == 1920 &&
            resolved.nodes[0].render_area.extent.height == 1080,
        "full-frame render area did not resolve from the current extent");
    require(resolved.nodes[0].color_attachments[0].format ==
                VK_FORMAT_R16G16B16A16_SFLOAT &&
            resolved.nodes[0].color_attachment_formats ==
                std::vector<VkFormat>{VK_FORMAT_R16G16B16A16_SFLOAT},
        "transient FP16 attachment did not resolve for dynamic rendering");
    require(resolved.nodes[1].color_attachments[0].format ==
                VK_FORMAT_B8G8R8A8_SRGB &&
            resolved.nodes[1].color_attachment_formats ==
                std::vector<VkFormat>{VK_FORMAT_B8G8R8A8_SRGB},
        "external attachment did not adopt the current swapchain format");
}

void depth_only_rain_pass_uses_fixed_extent()
{
    R5RenderGraphRenderingPlan plan;
    R5RenderGraphGraphicsNodePlan rain;
    rain.node_id = "rain_occlusion";
    rain.extent = {512, 512};
    rain.depth_attachment = R5RenderGraphDepthAttachmentPlan{
        "rain_occlusion.depth", R5RenderGraphImageFormat::D32Float,
        VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL};
    plan.nodes.push_back(rain);

    R5RenderGraphVulkanRenderingPlan resolved;
    std::string diagnostics;
    require(resolve_r5_render_graph_vulkan_rendering_plan(plan,
                {1920, 1080}, VK_FORMAT_B8G8R8A8_SRGB,
                resolved, diagnostics),
        diagnostics);
    require(resolved.nodes.size() == 1 &&
            resolved.nodes[0].render_area.extent.width == 512 &&
            resolved.nodes[0].render_area.extent.height == 512 &&
            resolved.nodes[0].color_attachment_formats.empty() &&
            resolved.nodes[0].depth_attachment &&
            resolved.nodes[0].depth_attachment->format == VK_FORMAT_D32_SFLOAT,
        "the rain depth-only pass did not retain its fixed extent and depth format");
}

void read_only_depth_inputs_lower_as_dynamic_rendering_attachments()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(graphics_node("rain", "overlay",
        "image2d<scene_color>", "transient"));
    R5RenderGraphNode& rain = description.nodes[0];
    R5RenderGraphInput depth;
    depth.name = "sceneDepth";
    depth.source = "scene.depth";
    depth.type = "image2d<depth>";
    depth.access = "read";
    depth.binding.emplace();
    depth.binding->resource_class = "depth_attachment";
    depth.binding->load_operation = "load";
    depth.binding->store_operation = "store";
    rain.inputs.push_back(std::move(depth));
    rain.pipeline->depth_test = "less_equal";

    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"rain", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"scene.depth", "image2d<depth>",
        R5RenderGraphImageFormat::D32Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageDepthAttachment});
    resources.images.push_back({"rain.overlay", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    const std::vector<R5RenderGraphShaderArtifact> artifacts = {
        artifact("rain")};
    R5RenderGraphRenderingPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_rendering_plan(description, compiled,
                resources, artifacts, plan, diagnostics), diagnostics);
    require(plan.nodes.size() == 1 && plan.nodes[0].depth_attachment &&
            plan.nodes[0].depth_attachment->source == "scene.depth" &&
            plan.nodes[0].depth_attachment->load_operation ==
                VK_ATTACHMENT_LOAD_OP_LOAD &&
            plan.nodes[0].depth_attachment->store_operation ==
                VK_ATTACHMENT_STORE_OP_NONE &&
            plan.nodes[0].depth_attachment->layout ==
                VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL &&
            plan.nodes[0].depth_test_enable &&
            !plan.nodes[0].depth_write_enable &&
            plan.nodes[0].depth_compare_operation == VK_COMPARE_OP_LESS_OR_EQUAL,
        "read-only scene depth did not become a depth-tested dynamic attachment");
}

void ui_work_nodes_lower_without_generic_shader_pipelines()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(ui_node());
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"main_ui", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"main_ui.color", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});

    R5RenderGraphRenderingPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_rendering_plan(description, compiled,
                resources, {}, plan, diagnostics), diagnostics);
    require(plan.nodes.size() == 1 &&
            plan.nodes[0].operation == R5RenderGraphGraphicsOperation::DrawUi &&
            plan.nodes[0].stages.empty() &&
            plan.nodes[0].color_attachments.size() == 1 &&
            plan.nodes[0].color_attachments[0].load_operation ==
                VK_ATTACHMENT_LOAD_OP_CLEAR,
        "UI work node acquired a generic shader pipeline contract");

    R5RenderGraphVulkanRenderingPlan resolved;
    require(resolve_r5_render_graph_vulkan_rendering_plan(plan, {1280, 720},
                VK_FORMAT_B8G8R8A8_SRGB, resolved, diagnostics), diagnostics);
    require(resolved.nodes.size() == 1 &&
            resolved.nodes[0].operation ==
                R5RenderGraphGraphicsOperation::DrawUi &&
            resolved.nodes[0].stages.empty(),
        "Vulkan rendering plan lost the specialized UI operation");
}

void invalid_ui_work_contract_preserves_previous_plan()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(ui_node());
    description.nodes[0].work->type = "draw_stream<world>";
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"main_ui", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"main_ui.color", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    R5RenderGraphRenderingPlan plan;
    plan.nodes.push_back({.node_id = "retained"});
    const R5RenderGraphRenderingPlan retained = plan;
    std::string diagnostics;
    require(!build_r5_render_graph_rendering_plan(description, compiled,
                resources, {}, plan, diagnostics) && plan == retained &&
            diagnostics.find("unsupported work contract") != std::string::npos,
        "invalid UI work contract replaced the previous rendering plan");
}

void procedural_work_lowers_json_vertex_count()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(graphics_node("rain", "overlay",
        "image2d<scene_color>", "transient"));
    description.nodes[0].work = R5RenderGraphWork{
        "builtin.draw.procedural", "draw<procedural>",
        "draw_procedural", {}, 15000U};
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"rain", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"rain.overlay", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    const std::vector artifacts = {artifact("rain")};
    R5RenderGraphRenderingPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_rendering_plan(description, compiled,
                resources, artifacts, plan, diagnostics), diagnostics);
    require(plan.nodes.size() == 1 &&
            plan.nodes[0].operation ==
                R5RenderGraphGraphicsOperation::DrawProcedural &&
            plan.nodes[0].vertex_count == 15000U,
        "procedural work did not retain its JSON vertex count");

    R5RenderGraphVulkanRenderingPlan resolved;
    require(resolve_r5_render_graph_vulkan_rendering_plan(plan, {1280, 720},
                VK_FORMAT_B8G8R8A8_SRGB, resolved, diagnostics), diagnostics);
    require(resolved.nodes[0].vertex_count == 15000U,
        "Vulkan rendering plan lost the procedural vertex count");
}

void ordered_in_place_blending_lowers_to_vulkan_state()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(graphics_node("blend", "unused",
        "image2d<scene_color>", "transient"));
    R5RenderGraphNode& blend = description.nodes[0];
    R5RenderGraphInput target;
    target.name = "sceneColor";
    target.source = "scene.color";
    target.type = "image2d<scene_color>";
    target.access = "read_write";
    target.binding = blend.outputs[0].binding;
    target.binding->load_operation = "load";
    blend.outputs.clear();
    blend.inputs.push_back(target);
    blend.pipeline->blend = true;
    blend.pipeline->blend_mode = "dual_source";
    blend.work = R5RenderGraphWork{"builtin.draw_stream.transparent",
        "draw_stream<ordered>", "draw_ordered"};
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"blend", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"scene.color", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    const std::vector artifacts = {artifact("blend")};
    R5RenderGraphRenderingPlan plan;
    std::string diagnostics;
    require(build_r5_render_graph_rendering_plan(description, compiled,
                resources, artifacts, plan, diagnostics), diagnostics);
    R5RenderGraphVulkanRenderingPlan resolved;
    require(resolve_r5_render_graph_vulkan_rendering_plan(plan, {1280, 720},
                VK_FORMAT_B8G8R8A8_SRGB, resolved, diagnostics), diagnostics);
    require(resolved.nodes.size() == 1 &&
            resolved.nodes[0].operation ==
                R5RenderGraphGraphicsOperation::DrawOrdered &&
            resolved.nodes[0].blend_enable &&
            resolved.nodes[0].blend_mode == R5RenderGraphBlendMode::DualSource &&
            resolved.nodes[0].color_attachments.size() == 1 &&
            resolved.nodes[0].color_attachments[0].source == "scene.color" &&
            resolved.nodes[0].color_attachments[0].load_operation ==
                VK_ATTACHMENT_LOAD_OP_LOAD &&
            resolved.nodes[0].color_attachments[0].store_operation ==
                VK_ATTACHMENT_STORE_OP_STORE,
        "in-place ordered blending lost its target, order, or blend state");

    const R5RenderGraphRenderingPlan retained = plan;
    for (const char* load : {"clear", "discard"})
    {
        blend.inputs[0].binding->load_operation = load;
        require(!build_r5_render_graph_rendering_plan(description, compiled,
                    resources, artifacts, plan, diagnostics) &&
                diagnostics.find("load and store") != std::string::npos &&
                plan == retained,
            "an in-place color target must keep its earlier contents");
    }
    blend.inputs[0].binding->load_operation = "load";
    blend.work->count_source = "cull.count";
    require(!build_r5_render_graph_rendering_plan(description, compiled,
                resources, artifacts, plan, diagnostics) &&
            diagnostics.find("unsupported work contract") != std::string::npos,
        "ordered work must not accept a GPU draw count");
}

void invalid_pipeline_state_preserves_previous_plan()
{
    R5RenderGraphDescription description;
    description.nodes.push_back(graphics_node("scene", "color",
        "image2d<scene_color>", "transient"));
    description.nodes[0].pipeline->cull = "diagonal";
    R5CompiledRenderGraph compiled;
    compiled.nodes.push_back({"scene", {}, 0, {}});
    R5RenderGraphResourcePlan resources;
    resources.images.push_back({"scene.color", "image2d<scene_color>",
        R5RenderGraphImageFormat::Rgba16Float,
        R5RenderGraphImageLifetime::Transient,
        R5RenderGraphImageColorAttachment});
    const std::vector<R5RenderGraphShaderArtifact> artifacts = {
        artifact("scene")};
    R5RenderGraphRenderingPlan plan;
    plan.nodes.push_back({.node_id = "retained"});
    const R5RenderGraphRenderingPlan retained = plan;
    std::string diagnostics;
    require(!build_r5_render_graph_rendering_plan(description, compiled,
                resources, artifacts, plan, diagnostics) &&
            diagnostics.find("unsupported") != std::string::npos &&
            plan == retained,
        "unsupported graphics state replaced the previous rendering plan");
}

void unresolved_present_format_preserves_previous_vulkan_plan()
{
    R5RenderGraphRenderingPlan plan;
    R5RenderGraphGraphicsNodePlan compose;
    compose.node_id = "compose";
    compose.color_attachments.push_back({"compose.frame", 0,
        R5RenderGraphImageFormat::ExternalPresent,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
    plan.nodes.push_back(std::move(compose));
    R5RenderGraphVulkanRenderingPlan resolved;
    resolved.nodes.push_back({.node_id = "retained"});
    const R5RenderGraphVulkanRenderingPlan retained = resolved;
    std::string diagnostics;
    require(!resolve_r5_render_graph_vulkan_rendering_plan(plan,
                {1280, 720}, VK_FORMAT_UNDEFINED, resolved, diagnostics) &&
            diagnostics.find("Vulkan format") != std::string::npos &&
            resolved == retained,
        "unresolved present format replaced the previous Vulkan plan");
}
} // namespace r5_render_graph_rendering_tests

int R5RenderGraphRenderingTests(int, char**)
{
    using namespace r5_render_graph_rendering_tests;

    graphics_nodes_lower_complete_dynamic_rendering_contracts();
    clockwise_front_faces_lower_to_vulkan_state();
    vulkan_resolution_uses_current_extent_and_present_format();
    depth_only_rain_pass_uses_fixed_extent();
    read_only_depth_inputs_lower_as_dynamic_rendering_attachments();
    ui_work_nodes_lower_without_generic_shader_pipelines();
    invalid_ui_work_contract_preserves_previous_plan();
    procedural_work_lowers_json_vertex_count();
    ordered_in_place_blending_lowers_to_vulkan_state();
    invalid_pipeline_state_preserves_previous_plan();
    unresolved_present_format_preserves_previous_vulkan_plan();
    return EXIT_SUCCESS;
}
