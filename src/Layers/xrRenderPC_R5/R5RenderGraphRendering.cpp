#include "R5RenderGraphRendering.h"

#include <algorithm>
#include <ranges>
#include <string_view>

namespace xray::render::r5
{
namespace
{
const R5RenderGraphImageResourcePlan* image_resource(
    const R5RenderGraphResourcePlan& resources, std::string_view source)
{
    const auto found = std::ranges::find(
        resources.images, source, &R5RenderGraphImageResourcePlan::source);
    return found == resources.images.end() ? nullptr : &*found;
}

const R5RenderGraphShaderArtifact* shader_artifact(
    std::span<const R5RenderGraphShaderArtifact> artifacts,
    std::string_view node_id)
{
    const auto found = std::ranges::find(
        artifacts, node_id, &R5RenderGraphShaderArtifact::node_id);
    return found == artifacts.end() ? nullptr : &*found;
}

R5OrderedStream ordered_stream(std::string_view source)
{
    if (source == "builtin.draw_stream.wallmarks")
        return R5OrderedStream::Wallmarks;
    if (source == "builtin.draw_stream.water")
        return R5OrderedStream::Water;
    if (source == "builtin.draw_stream.transparent")
        return R5OrderedStream::Transparent;
    if (source == "builtin.draw_stream.distortion")
        return R5OrderedStream::Distortion;
    if (source == "builtin.draw_stream.flares")
        return R5OrderedStream::Flares;
    return R5OrderedStream::None;
}

bool lower_stages(const R5RenderGraphNode& node,
    std::span<const R5RenderGraphShaderArtifact> artifacts,
    R5RenderGraphGraphicsNodePlan& plan, std::string& diagnostics)
{
    const R5RenderGraphShaderArtifact* artifact =
        shader_artifact(artifacts, node.id);
    if (!artifact)
    {
        diagnostics = "Graphics node '" + node.id +
            "' has no compiled shader artifact";
        return false;
    }
    const auto vertex = std::ranges::find(artifact->stages,
        R5ShaderStage::Vertex, &R5RenderGraphShaderStageArtifact::stage);
    if (vertex == artifact->stages.end() || vertex->spirv.empty())
    {
        diagnostics = "Graphics node '" + node.id +
            "' is missing a compiled vertex stage";
        return false;
    }
    plan.stages.push_back({vertex->stage, vertex->source_identity,
        vertex->entry_point, vertex->spirv});
    const auto fragment = std::ranges::find(artifact->stages,
        R5ShaderStage::Fragment, &R5RenderGraphShaderStageArtifact::stage);
    if (fragment != artifact->stages.end())
        plan.stages.push_back({fragment->stage, fragment->source_identity,
            fragment->entry_point, fragment->spirv});
    if (artifact->stages.size() != plan.stages.size())
    {
        diagnostics = "Graphics node '" + node.id +
            "' has unsupported shader stages";
        return false;
    }
    return true;
}

bool lower_attachments(const R5RenderGraphNode& node,
    const R5RenderGraphResourcePlan& resources,
    R5RenderGraphGraphicsNodePlan& plan, std::string& diagnostics)
{
    const auto load_operation = [](std::string_view value,
                                   VkAttachmentLoadOp& result) {
        if (value == "discard")
            result = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        else if (value == "clear")
            result = VK_ATTACHMENT_LOAD_OP_CLEAR;
        else if (value == "load")
            result = VK_ATTACHMENT_LOAD_OP_LOAD;
        else
            return false;
        return true;
    };
    const auto store_operation = [](std::string_view value,
                                    VkAttachmentStoreOp& result) {
        if (value == "store")
            result = VK_ATTACHMENT_STORE_OP_STORE;
        else if (value == "discard")
            result = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        else
            return false;
        return true;
    };
    for (const R5RenderGraphInput& input : node.inputs)
    {
        if (input.binding &&
            input.binding->resource_class == "color_attachment")
        {
            const R5RenderGraphImageResourcePlan* image =
                image_resource(resources, input.source);
            R5RenderGraphColorAttachmentPlan attachment;
            if (!image || !input.binding->location ||
                !load_operation(input.binding->load_operation,
                    attachment.load_operation) ||
                !store_operation(input.binding->store_operation,
                    attachment.store_operation) ||
                // A pass of UI draws may reuse the memory of an image that
                // earlier passes have read.
                (attachment.load_operation != VK_ATTACHMENT_LOAD_OP_LOAD &&
                    (node.program ||
                        attachment.load_operation != VK_ATTACHMENT_LOAD_OP_CLEAR)) ||
                attachment.store_operation != VK_ATTACHMENT_STORE_OP_STORE)
            {
                diagnostics = "Graphics color input '" + node.id + "." +
                    input.name +
                    "' must load and store an earlier color image at an attachment location";
                return false;
            }
            attachment.source = input.source;
            attachment.location = *input.binding->location;
            attachment.format = image->format;
            plan.color_attachments.push_back(std::move(attachment));
            continue;
        }
        if (!input.binding ||
            input.binding->resource_class != "depth_attachment")
        {
            continue;
        }
        const R5RenderGraphImageResourcePlan* image =
            image_resource(resources, input.source);
        if (!image || plan.depth_attachment ||
            (input.access != "read" && input.access != "read_write") ||
            input.type != "image2d<depth>" ||
            image->format != R5RenderGraphImageFormat::D32Float)
        {
            diagnostics = "Graphics depth input '" + node.id + "." +
                input.name + "' has an invalid resource or duplicate attachment";
            return false;
        }
        R5RenderGraphDepthAttachmentPlan attachment;
        attachment.source = input.source;
        attachment.format = image->format;
        attachment.layout = input.access == "read_write" ?
            VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL :
            VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL;
        if (!load_operation(input.binding->load_operation,
                attachment.load_operation) ||
            !store_operation(input.binding->store_operation,
                attachment.store_operation))
        {
            diagnostics = "Graphics depth input '" + node.id + "." +
                input.name + "' has an unsupported load or store operation";
            return false;
        }
        // A read-only attachment must not count as a write of the image that the
        // same node may sample.
        if (input.access == "read" &&
            attachment.store_operation == VK_ATTACHMENT_STORE_OP_STORE)
        {
            attachment.store_operation = VK_ATTACHMENT_STORE_OP_NONE;
        }
        if (plan.extent != R5RenderGraphExtent2D{} &&
            plan.extent != image->extent)
        {
            diagnostics = "Graphics depth input '" + node.id + "." +
                input.name + "' does not match the other attachment extents";
            return false;
        }
        plan.extent = image->extent;
        plan.depth_attachment = std::move(attachment);
    }
    for (const R5RenderGraphOutput& output : node.outputs)
    {
        const std::string source = node.id + "." + output.name;
        const R5RenderGraphImageResourcePlan* image =
            image_resource(resources, source);
        if (!image)
            continue;
        if (output.binding &&
            output.binding->resource_class == "depth_attachment")
        {
            if (plan.depth_attachment ||
                image->format != R5RenderGraphImageFormat::D32Float)
            {
                diagnostics = "Graphics depth output '" + source +
                    "' has an invalid format, extent, or duplicate attachment";
                return false;
            }
            R5RenderGraphDepthAttachmentPlan attachment;
            attachment.source = source;
            attachment.format = image->format;
            if (!load_operation(output.binding->load_operation,
                    attachment.load_operation) ||
                !store_operation(output.binding->store_operation,
                    attachment.store_operation))
            {
                diagnostics = "Graphics depth output '" + source +
                    "' has an unsupported load or store operation";
                return false;
            }
            if (plan.extent != R5RenderGraphExtent2D{} &&
                plan.extent != image->extent)
            {
                diagnostics = "Graphics depth output '" + source +
                    "' does not match the other attachment extents";
                return false;
            }
            plan.extent = image->extent;
            plan.depth_attachment = std::move(attachment);
            continue;
        }
        if (!output.binding ||
            output.binding->resource_class != "color_attachment" ||
            !output.binding->location)
        {
            diagnostics = "Graphics output '" + source +
                "' has no color-attachment location";
            return false;
        }
        R5RenderGraphColorAttachmentPlan attachment;
        attachment.source = source;
        attachment.location = *output.binding->location;
        attachment.format = image->format;
        const bool valid_extent =
            (image->extent == R5RenderGraphExtent2D{} &&
                image->format != R5RenderGraphImageFormat::ExternalPresent &&
                output.extent == "frame") ||
            (image->format == R5RenderGraphImageFormat::ExternalPresent &&
                output.extent == "swapchain");
        if (!valid_extent)
        {
            diagnostics = "Graphics output '" + source +
                "' does not use its required full-frame extent";
            return false;
        }
        if (plan.extent != R5RenderGraphExtent2D{} &&
            plan.extent != image->extent)
        {
            diagnostics = "Graphics output '" + source +
                "' does not match the other attachment extents";
            return false;
        }
        plan.extent = image->extent;
        if (!load_operation(output.binding->load_operation,
                attachment.load_operation))
        {
            diagnostics = "Graphics output '" + source +
                "' has unsupported load operation '" +
                output.binding->load_operation + "'";
            return false;
        }
        if (!store_operation(output.binding->store_operation,
                attachment.store_operation))
        {
            diagnostics = "Graphics output '" + source +
                "' has unsupported store operation '" +
                output.binding->store_operation + "'";
            return false;
        }
        plan.color_attachments.push_back(std::move(attachment));
    }
    std::ranges::sort(plan.color_attachments, {},
        &R5RenderGraphColorAttachmentPlan::location);
    if (plan.color_attachments.empty() && !plan.depth_attachment)
    {
        diagnostics = "Graphics node '" + node.id +
            "' has no color attachments";
        return false;
    }
    for (std::size_t index = 0; index < plan.color_attachments.size(); ++index)
    {
        if (plan.color_attachments[index].location != index)
        {
            diagnostics = "Graphics node '" + node.id +
                "' color-attachment locations must be contiguous from zero";
            return false;
        }
    }
    return true;
}

bool lower_pipeline(const R5RenderGraphNode& node,
    R5RenderGraphGraphicsNodePlan& plan, std::string& diagnostics)
{
    if (!node.pipeline)
    {
        diagnostics = "Graphics node '" + node.id +
            "' has no pipeline contract";
        return false;
    }
    const R5RenderGraphPipeline& pipeline = *node.pipeline;
    if (pipeline.topology != "triangle_list" || !pipeline.depth_write ||
        !pipeline.blend)
    {
        diagnostics = "Graphics node '" + node.id +
            "' uses pipeline state unsupported by this rendering slice";
        return false;
    }
    plan.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    if (pipeline.cull == "none")
        plan.cull_mode = VK_CULL_MODE_NONE;
    else if (pipeline.cull == "back")
        plan.cull_mode = VK_CULL_MODE_BACK_BIT;
    else if (pipeline.cull == "front")
        plan.cull_mode = VK_CULL_MODE_FRONT_BIT;
    else
    {
        diagnostics = "Graphics node '" + node.id +
            "' uses unsupported cull mode '" + pipeline.cull + "'";
        return false;
    }
    if (pipeline.front_face.empty() ||
        pipeline.front_face == "counter_clockwise")
    {
        plan.front_face = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    }
    else if (pipeline.front_face == "clockwise")
        plan.front_face = VK_FRONT_FACE_CLOCKWISE;
    else
    {
        diagnostics = "Graphics node '" + node.id +
            "' uses unsupported front-face winding '" +
            pipeline.front_face + "'";
        return false;
    }
    if (pipeline.depth_test == "disabled")
    {
        plan.depth_test_enable = false;
        plan.depth_compare_operation = VK_COMPARE_OP_ALWAYS;
    }
    else if (pipeline.depth_test == "always")
    {
        // Unlike a disabled test, this one can write depth.
        plan.depth_test_enable = true;
        plan.depth_compare_operation = VK_COMPARE_OP_ALWAYS;
    }
    else if (pipeline.depth_test == "greater_equal")
    {
        plan.depth_test_enable = true;
        plan.depth_compare_operation = VK_COMPARE_OP_GREATER_OR_EQUAL;
    }
    else if (pipeline.depth_test == "equal")
    {
        plan.depth_test_enable = true;
        plan.depth_compare_operation = VK_COMPARE_OP_EQUAL;
    }
    else if (pipeline.depth_test == "less_equal")
    {
        plan.depth_test_enable = true;
        plan.depth_compare_operation = VK_COMPARE_OP_LESS_OR_EQUAL;
    }
    else
    {
        diagnostics = "Graphics node '" + node.id +
            "' uses unsupported depth test '" + pipeline.depth_test + "'";
        return false;
    }
    plan.depth_write_enable = *pipeline.depth_write;
    plan.blend_enable = *pipeline.blend;
    if (pipeline.blend_mode.empty() || pipeline.blend_mode == "alpha")
        plan.blend_mode = R5RenderGraphBlendMode::Alpha;
    else if (pipeline.blend_mode == "dual_source" && plan.blend_enable)
        plan.blend_mode = R5RenderGraphBlendMode::DualSource;
    else if (pipeline.blend_mode == "additive" && plan.blend_enable)
        plan.blend_mode = R5RenderGraphBlendMode::Additive;
    else
    {
        diagnostics = "Graphics node '" + node.id +
            "' uses unsupported blend mode '" + pipeline.blend_mode + "'";
        return false;
    }
    return true;
}
} // namespace

bool build_r5_render_graph_rendering_plan(
    const R5RenderGraphDescription& description,
    const R5CompiledRenderGraph& compiled,
    const R5RenderGraphResourcePlan& resources,
    std::span<const R5RenderGraphShaderArtifact> artifacts,
    R5RenderGraphRenderingPlan& plan, std::string& diagnostics)
{
    diagnostics.clear();
    R5RenderGraphRenderingPlan candidate;
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        if (compiled_node.description_index >= description.nodes.size())
        {
            diagnostics = "Compiled render-graph node index is invalid";
            return false;
        }
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        if (node.kind == R5RenderGraphNodeKind::Compute)
        {
            const R5RenderGraphShaderArtifact* artifact =
                shader_artifact(artifacts, node.id);
            if (!artifact || artifact->stages.size() != 1 ||
                artifact->stages[0].stage != R5ShaderStage::Compute ||
                artifact->stages[0].spirv.empty())
            {
                diagnostics = "Compute node '" + node.id +
                    "' has no compiled compute shader artifact";
                return false;
            }
            std::uint32_t element_count = 0U;
            auto work = R5RenderGraphComputeWork::Elements;
            if (node.work && node.work->operation == "dispatch_skin_batches")
                work = R5RenderGraphComputeWork::SkinBatches;
            else if (node.work && node.work->operation == "dispatch_frame_tiles")
                work = R5RenderGraphComputeWork::FrameTiles;
            if (work != R5RenderGraphComputeWork::Elements)
            {
                if (node.work->source != "builtin.dispatch.compute" ||
                    node.work->type != "dispatch<compute>" ||
                    node.work->element_count || !node.work->count_source.empty() ||
                    node.work->vertex_count || node.push_constants)
                {
                    diagnostics = "Compute node '" + node.id +
                        "' has an unsupported work contract";
                    return false;
                }
            }
            else if (node.work)
            {
                if (node.work->source != "builtin.dispatch.compute" ||
                    node.work->type != "dispatch<compute>" ||
                    node.work->operation != "dispatch" ||
                    !node.work->element_count ||
                    !node.work->count_source.empty() ||
                    node.work->vertex_count || node.push_constants)
                {
                    diagnostics = "Compute node '" + node.id +
                        "' has an unsupported work contract";
                    return false;
                }
                element_count = *node.work->element_count;
            }
            else if (!node.push_constants)
            {
                diagnostics = "Compute node '" + node.id +
                    "' has neither fixed dispatch work nor cull constants";
                return false;
            }
            std::uint32_t view_index = 0U;
            if (node.push_constants)
            {
                const auto value = std::ranges::find(
                    node.push_constants->values, std::string_view("viewIndex"),
                    &R5RenderGraphPushConstantValue::name);
                if (value != node.push_constants->values.end() &&
                    value->source == "builtin.frame.rainViewIndex")
                {
                    view_index = 1U;
                }
                else if (value != node.push_constants->values.end() &&
                    value->source == "builtin.frame.sunCascade0ViewIndex")
                {
                    view_index = 2U;
                }
                else if (value != node.push_constants->values.end() &&
                    value->source == "builtin.frame.sunCascade1ViewIndex")
                {
                    view_index = 3U;
                }
                else if (value != node.push_constants->values.end() &&
                    value->source == "builtin.frame.sunCascade2ViewIndex")
                {
                    view_index = 4U;
                }
                else if (value != node.push_constants->values.end() &&
                    value->source == "builtin.frame.wetViewIndex")
                {
                    view_index = 5U;
                }
            }
            candidate.compute_nodes.push_back({node.id,
                {R5ShaderStage::Compute,
                    artifact->stages[0].source_identity,
                    artifact->stages[0].entry_point,
                    artifact->stages[0].spirv}, element_count, view_index, work});
            continue;
        }
        if (node.kind != R5RenderGraphNodeKind::Graphics)
            continue;
        R5RenderGraphGraphicsNodePlan node_plan;
        node_plan.node_id = node.id;
        if (!node.program && node.work)
        {
            if ((node.work->source != "builtin.draw_stream.ui" &&
                    node.work->source != "builtin.draw_stream.captured_ui") ||
                node.work->type != "draw_stream<ui>" ||
                node.work->operation != "draw_ui" ||
                !node.work->count_source.empty())
            {
                diagnostics = "Graphics node '" + node.id +
                    "' has an unsupported work contract";
                return false;
            }
            node_plan.operation = R5RenderGraphGraphicsOperation::DrawUi;
        }
        else if (!node.program)
        {
            diagnostics = "Graphics node '" + node.id +
                "' has neither a shader program nor a work contract";
            return false;
        }
        else if (node.work)
        {
            if (node.work->operation == "draw_procedural" &&
                ((node.work->source == "builtin.draw.procedural" &&
                     node.work->type == "draw<procedural>") ||
                    (ordered_stream(node.work->source) !=
                            R5OrderedStream::None &&
                        node.work->type == "draw_stream<ordered>")) &&
                node.work->count_source.empty() &&
                node.work->vertex_count)
            {
                // A stream as source: the draw prepares an input of the pass
                // that draws the stream, and is skipped when it is empty.
                node_plan.ordered_stream = ordered_stream(node.work->source);
                node_plan.operation =
                    R5RenderGraphGraphicsOperation::DrawProcedural;
                node_plan.vertex_count = *node.work->vertex_count;
            }
            else if (node.work->operation == "draw_ordered" &&
                ordered_stream(node.work->source) != R5OrderedStream::None &&
                node.work->type == "draw_stream<ordered>" &&
                node.work->count_source.empty() &&
                !node.work->vertex_count)
            {
                node_plan.operation =
                    R5RenderGraphGraphicsOperation::DrawOrdered;
                node_plan.ordered_stream = ordered_stream(node.work->source);
            }
            else if (node.work->operation == "draw_instanced" &&
                node.work->source == "builtin.draw_stream.grass" &&
                node.work->type == "draw_stream<instanced>" &&
                node.work->count_source.empty() &&
                !node.work->vertex_count)
            {
                node_plan.operation =
                    R5RenderGraphGraphicsOperation::DrawInstanced;
            }
            else if (!node.work->type.starts_with("draw_stream<") ||
                (node.work->operation != "draw_indirect" &&
                    node.work->operation != "draw_indexed_indirect") ||
                node.work->count_source.empty() ||
                node.work->vertex_count)
            {
                diagnostics = "Graphics node '" + node.id +
                    "' has an unsupported work contract";
                return false;
            }
            else
            {
                node_plan.operation = node.work->operation == "draw_indirect" ?
                    R5RenderGraphGraphicsOperation::DrawIndirect :
                    R5RenderGraphGraphicsOperation::DrawIndexedIndirect;
                node_plan.work_source = node.work->source;
                node_plan.work_count_source = node.work->count_source;
            }
        }
        if ((node_plan.operation != R5RenderGraphGraphicsOperation::DrawUi &&
                (!lower_stages(node, artifacts, node_plan, diagnostics) ||
                    !lower_pipeline(node, node_plan, diagnostics))) ||
            !lower_attachments(node, resources, node_plan, diagnostics))
        {
            return false;
        }
        if (node_plan.operation != R5RenderGraphGraphicsOperation::DrawUi &&
            !node_plan.color_attachments.empty() &&
            std::ranges::none_of(node_plan.stages, [](const auto& stage) {
                return stage.stage == R5ShaderStage::Fragment;
            }))
        {
            diagnostics = "Graphics node '" + node.id +
                "' has color attachments but no fragment stage";
            return false;
        }
        candidate.nodes.push_back(std::move(node_plan));
    }
    plan = std::move(candidate);
    return true;
}

void resize_r5_render_graph_depth_image(std::string_view source, R5RenderGraphExtent2D extent,
    R5RenderGraphResourcePlan& resources, R5RenderGraphRenderingPlan& plan)
{
    for (R5RenderGraphImageResourcePlan& image : resources.images)
    {
        if (image.source == source)
            image.extent = extent;
    }
    for (R5RenderGraphGraphicsNodePlan& node : plan.nodes)
    {
        if (node.depth_attachment && node.depth_attachment->source == source)
            node.extent = extent;
    }
}

void scale_r5_render_graph_scene(R5RenderGraphExtent2D scene, R5RenderGraphResourcePlan& resources,
    R5RenderGraphRenderingPlan& plan)
{
    const auto node = std::ranges::find(
        plan.nodes, R5ScaledSceneNode, &R5RenderGraphGraphicsNodePlan::node_id);
    if (node == plan.nodes.end())
        return;
    if (scene == R5RenderGraphExtent2D{})
    {
        // Nothing draws or reads this image then.
        node->extent = {1, 1};
        const auto image = std::ranges::find(resources.images,
            node->color_attachments.front().source, &R5RenderGraphImageResourcePlan::source);
        image->extent = node->extent;
        return;
    }
    resources.scene_extent = scene;
    std::vector<std::string_view> screen_images;
    for (R5RenderGraphGraphicsNodePlan& other : plan.nodes)
    {
        if (other.extent != R5RenderGraphExtent2D{})
            continue;
        if (other.operation == R5RenderGraphGraphicsOperation::DrawUi)
            screen_images.push_back(other.color_attachments.front().source);
        else if (std::ranges::none_of(other.color_attachments, [](const auto& attachment) {
                     return attachment.format == R5RenderGraphImageFormat::ExternalPresent; }))
            other.extent = scene;
    }
    for (R5RenderGraphImageResourcePlan& image : resources.images)
    {
        if (image.lifetime == R5RenderGraphImageLifetime::Transient &&
            image.extent == R5RenderGraphExtent2D{} &&
            !std::ranges::contains(screen_images, image.source))
            image.extent = scene;
    }
}

bool resolve_r5_render_graph_vulkan_rendering_plan(
    const R5RenderGraphRenderingPlan& plan, VkExtent2D extent,
    VkFormat external_present_format,
    R5RenderGraphVulkanRenderingPlan& resolved, std::string& diagnostics)
{
    diagnostics.clear();
    if (extent.width == 0 || extent.height == 0)
    {
        diagnostics = "Render-graph rendering extent is empty";
        return false;
    }
    R5RenderGraphVulkanRenderingPlan candidate;
    candidate.compute_nodes.reserve(plan.compute_nodes.size());
    for (const R5RenderGraphComputeNodePlan& node : plan.compute_nodes)
        candidate.compute_nodes.push_back(
            {node.node_id, node.stage, node.element_count, node.view_index, node.work});
    candidate.nodes.reserve(plan.nodes.size());
    for (const R5RenderGraphGraphicsNodePlan& node : plan.nodes)
    {
        R5RenderGraphVulkanGraphicsNodePlan lowered;
        lowered.node_id = node.node_id;
        lowered.operation = node.operation;
        lowered.work_source = node.work_source;
        lowered.work_count_source = node.work_count_source;
        lowered.ordered_stream = node.ordered_stream;
        lowered.vertex_count = node.vertex_count;
        lowered.render_area.extent = node.extent.width != 0 &&
                node.extent.height != 0 ?
            VkExtent2D{node.extent.width, node.extent.height} : extent;
        lowered.stages = node.stages;
        lowered.topology = node.topology;
        lowered.cull_mode = node.cull_mode;
        lowered.front_face = node.front_face;
        lowered.depth_test_enable = node.depth_test_enable;
        lowered.depth_write_enable = node.depth_write_enable;
        lowered.depth_compare_operation = node.depth_compare_operation;
        lowered.blend_enable = node.blend_enable;
        lowered.blend_mode = node.blend_mode;
        lowered.samples = node.samples;
        if (node.depth_attachment)
        {
            if (node.depth_attachment->format !=
                R5RenderGraphImageFormat::D32Float)
            {
                diagnostics = "Graphics node '" + node.node_id +
                    "' could not resolve its depth attachment format";
                return false;
            }
            lowered.depth_attachment = {
                node.depth_attachment->source, VK_FORMAT_D32_SFLOAT,
                node.depth_attachment->load_operation,
                node.depth_attachment->store_operation,
                node.depth_attachment->layout};
        }
        for (const R5RenderGraphColorAttachmentPlan& attachment :
            node.color_attachments)
        {
            VkFormat format = VK_FORMAT_UNDEFINED;
            if (attachment.format == R5RenderGraphImageFormat::Rgba8Unorm)
                format = VK_FORMAT_R8G8B8A8_UNORM;
            else if (attachment.format == R5RenderGraphImageFormat::Rg8Unorm)
                format = VK_FORMAT_R8G8_UNORM;
            else if (attachment.format == R5RenderGraphImageFormat::Rg16Float)
                format = VK_FORMAT_R16G16_SFLOAT;
            else if (attachment.format == R5RenderGraphImageFormat::Rgba16Float)
                format = VK_FORMAT_R16G16B16A16_SFLOAT;
            else if (attachment.format ==
                R5RenderGraphImageFormat::ExternalPresent)
            {
                format = external_present_format;
            }
            if (format == VK_FORMAT_UNDEFINED)
            {
                diagnostics = "Graphics node '" + node.node_id +
                    "' could not resolve attachment '" + attachment.source +
                    "' to a Vulkan format";
                return false;
            }
            lowered.color_attachments.push_back({attachment.source,
                attachment.location, format, attachment.load_operation,
                attachment.store_operation, attachment.layout});
            lowered.color_attachment_formats.push_back(format);
        }
        candidate.nodes.push_back(std::move(lowered));
    }
    resolved = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
