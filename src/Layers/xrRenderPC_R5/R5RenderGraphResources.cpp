#include "R5RenderGraphResources.h"

#include <algorithm>
#include <ranges>
#include <string_view>
#include <tuple>

namespace xray::render::r5
{
namespace
{
const R5RenderGraphNodeLayout* node_layout(
    const R5RenderGraphLayoutPlan& layout, std::string_view node_id)
{
    const auto found = std::ranges::find(
        layout.nodes, node_id, &R5RenderGraphNodeLayout::node_id);
    return found == layout.nodes.end() ? nullptr : &*found;
}

R5RenderGraphImageResourcePlan* image_resource(
    R5RenderGraphResourcePlan& plan, std::string_view source)
{
    const auto found = std::ranges::find(
        plan.images, source, &R5RenderGraphImageResourcePlan::source);
    return found == plan.images.end() ? nullptr : &*found;
}
} // namespace

bool build_r5_render_graph_resource_plan(
    const R5RenderGraphDescription& description,
    const R5CompiledRenderGraph& compiled,
    const R5RenderGraphLayoutPlan& layout,
    R5RenderGraphResourcePlan& plan, std::string& diagnostics)
{
    diagnostics.clear();
    R5RenderGraphResourcePlan candidate;
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        if (compiled_node.description_index >= description.nodes.size())
        {
            diagnostics = "Compiled render-graph node index is invalid";
            return false;
        }
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        for (const R5RenderGraphOutput& output : node.outputs)
        {
            if (!output.type.starts_with("image2d<"))
                continue;
            R5RenderGraphImageResourcePlan image;
            image.source = node.id + "." + output.name;
            image.type = output.type;
            if (output.type == "image2d<scene_color>")
            {
                if (output.lifetime != "transient" ||
                    (!output.extent.empty() && output.extent != "frame" &&
                        output.extent != "swapchain"))
                {
                    diagnostics = "Graph image '" + image.source +
                        "' must be a transient frame-sized scene color";
                    return false;
                }
                image.format = R5RenderGraphImageFormat::Rgba16Float;
                image.lifetime = R5RenderGraphImageLifetime::Transient;
            }
            else if (output.type == R5PresentFrameType)
            {
                if (output.lifetime != "external")
                {
                    diagnostics = "Present image '" + image.source +
                        "' must use external lifetime";
                    return false;
                }
                image.format = R5RenderGraphImageFormat::ExternalPresent;
                image.lifetime = R5RenderGraphImageLifetime::External;
            }
            else
            {
                diagnostics = "Graph image '" + image.source +
                    "' uses unsupported type '" + output.type + "'";
                return false;
            }
            if (!output.binding ||
                output.binding->resource_class != "color_attachment")
            {
                diagnostics = "Graph image '" + image.source +
                    "' must be produced as a color attachment";
                return false;
            }
            image.usage = R5RenderGraphImageColorAttachment;
            candidate.images.push_back(std::move(image));
        }
    }

    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        const R5RenderGraphNodeLayout* physical =
            node_layout(layout, node.id);
        if (!physical)
        {
            diagnostics = "Live node '" + node.id +
                "' has no lowered Vulkan layout";
            return false;
        }
        for (const R5RenderGraphInput& input : node.inputs)
        {
            R5RenderGraphImageResourcePlan* image =
                image_resource(candidate, input.source);
            if (!image)
                continue;
            if (image->lifetime == R5RenderGraphImageLifetime::External)
            {
                diagnostics = "External present image '" + input.source +
                    "' cannot be consumed inside the graph";
                return false;
            }
            if (!input.binding ||
                (input.binding->resource_class != "sampled_image" &&
                    input.binding->resource_class != "storage_image"))
            {
                diagnostics = "Graph image input '" + node.id + "." +
                    input.name + "' must use sampled_image or storage_image";
                return false;
            }
            const auto binding = std::ranges::find_if(
                physical->local_set.bindings, [&](const auto& value) {
                    return value.semantic_source == input.source &&
                        value.shader_resource_name == input.name;
                });
            if (binding == physical->local_set.bindings.end())
            {
                diagnostics = "Graph image input '" + node.id + "." +
                    input.name + "' has no matching set-2 descriptor";
                return false;
            }
            const R5SpirvDescriptorKind expected =
                input.binding->resource_class == "sampled_image" ?
                R5SpirvDescriptorKind::SampledImage :
                R5SpirvDescriptorKind::StorageImage;
            if (binding->kind != expected)
            {
                diagnostics = "Graph image input '" + node.id + "." +
                    input.name + "' descriptor kind changed during lowering";
                return false;
            }
            image->usage |= expected == R5SpirvDescriptorKind::SampledImage ?
                R5RenderGraphImageSampled : R5RenderGraphImageStorage;
            candidate.image_descriptors.push_back(
                {node.id, input.source, binding->binding, expected});
        }
    }

    std::ranges::sort(candidate.images, {},
        &R5RenderGraphImageResourcePlan::source);
    std::ranges::sort(candidate.image_descriptors,
        [](const auto& left, const auto& right) {
            return std::tie(left.node_id, left.binding, left.source) <
                std::tie(right.node_id, right.binding, right.source);
        });
    plan = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
