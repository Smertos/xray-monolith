#include "R5RenderGraphResources.h"

#include "R5GameplayScene.h"

#include <algorithm>
#include <charconv>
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

R5RenderGraphBufferResourcePlan* buffer_resource(
    R5RenderGraphResourcePlan& plan, std::string_view source)
{
    const auto found = std::ranges::find(
        plan.buffers, source, &R5RenderGraphBufferResourcePlan::source);
    return found == plan.buffers.end() ? nullptr : &*found;
}

bool buffer_type(std::string_view type)
{
    return type.starts_with("storage_buffer<") ||
        type == "byte_address_buffer" || type.starts_with("draw_stream<");
}

std::uint32_t graph_buffer_element_size(std::string_view type)
{
    if (type == "storage_buffer<R5DrawRecord>")
        return 32;
    if (type == "storage_buffer<uint>" || type == "storage_buffer<float>")
        return 4;
    if (type == "storage_buffer<R5RainDropRecord>")
        return sizeof(R5GpuRainDropRecord);
    if (type == "storage_buffer<R5RainSplashRecord>")
        return sizeof(R5GpuRainSplashRecord);
    if (type == "storage_buffer<R5RainVisibleIndex>")
        return sizeof(std::uint32_t);
    if (type == "storage_buffer<R5ExposureState>")
        return 16;
    if (type == "storage_buffer<R5LuminanceTile>")
        return sizeof(float);
    if (type == "storage_buffer<R5BloomTexel>")
        return sizeof(std::uint32_t);
    // A bit for each light of the scene.
    if (type == "storage_buffer<R5LightTile>")
        return R5GameplayMaxLights / 8U;
    if (type == "storage_buffer<R5ShadowViewState>")
        return 8;
    // 64 lights of 32 bytes, their number, and a word for each.
    if (type == "storage_buffer<R5ShadowSearch>")
        return R5GameplayMaxLocalShadows * 36U + 16U;
    if (type == "storage_buffer<R5SunViewState>")
        return 32;
    if (type.starts_with("draw_stream<"))
        return 16;
    return 0;
}

std::uint32_t graph_buffer_element_capacity(std::string_view type)
{
    if (type == "storage_buffer<uint>" ||
        type == "storage_buffer<R5ExposureState>" ||
        type == "storage_buffer<R5ShadowSearch>" ||
        type == "draw_stream<rain_streaks>" ||
        type == "draw_stream<rain_splashes>")
    {
        return 1U;
    }
    if (type == "storage_buffer<R5RainDropRecord>")
        return 2500U;
    if (type == "storage_buffer<R5RainSplashRecord>")
        return 1000U;
    if (type == "storage_buffer<R5RainVisibleIndex>")
        return 2500U;
    if (type == "storage_buffer<R5LuminanceTile>")
        return 1024U;
    if (type == "storage_buffer<R5BloomTexel>")
        return 65'536U;
    if (type == "storage_buffer<R5LightTile>")
        return 128U * 72U;
    if (type == "storage_buffer<R5ShadowViewState>")
        return R5ShadowViewStates;
    if (type == "storage_buffer<R5SunViewState>")
        return 3U;
    return R5GameplayMaxDraws;
}

bool parse_fixed_extent(std::string_view value, R5RenderGraphExtent2D& extent)
{
    const std::size_t separator = value.find('x');
    if (separator == std::string_view::npos || separator == 0U ||
        separator + 1U == value.size())
    {
        return false;
    }
    const auto parse_dimension = [](std::string_view text,
                                     std::uint32_t& dimension) {
        const char* begin = text.data();
        const char* end = begin + text.size();
        const auto result = std::from_chars(begin, end, dimension);
        return result.ec == std::errc{} && result.ptr == end && dimension != 0U;
    };
    return parse_dimension(value.substr(0U, separator), extent.width) &&
        parse_dimension(value.substr(separator + 1U), extent.height);
}

const R5RenderGraphDescriptorBindingLayout* descriptor_binding(
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphNodeLayout* physical, std::string_view source,
    std::string_view resource_name, std::uint32_t& descriptor_set)
{
    for (std::uint32_t set = 0; set != layout.shared_sets.size(); ++set)
    {
        const auto found = std::ranges::find_if(
            layout.shared_sets[set].bindings, [&](const auto& value) {
                return value.semantic_source == source;
            });
        if (found != layout.shared_sets[set].bindings.end())
        {
            descriptor_set = set;
            return &*found;
        }
    }
    if (!physical)
        return nullptr;
    const auto found = std::ranges::find_if(
        physical->local_set.bindings, [&](const auto& value) {
            return value.semantic_source == source &&
                value.shader_resource_name == resource_name;
        });
    if (found == physical->local_set.bindings.end())
        return nullptr;
    descriptor_set = 2;
    return &*found;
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
            if (buffer_type(output.type))
            {
                R5RenderGraphBufferResourcePlan buffer;
                buffer.source = node.id + "." + output.name;
                buffer.type = output.type;
                buffer.element_size = graph_buffer_element_size(output.type);
                buffer.element_capacity =
                    graph_buffer_element_capacity(output.type);
                if (output.lifetime == "transient")
                    buffer.lifetime = R5RenderGraphBufferLifetime::Transient;
                else if (output.lifetime == "persistent")
                    buffer.lifetime = R5RenderGraphBufferLifetime::Persistent;
                else
                    buffer.lifetime = R5RenderGraphBufferLifetime::External;
                if (buffer.lifetime == R5RenderGraphBufferLifetime::External ||
                    buffer.element_size == 0 || !output.binding ||
                    output.binding->resource_class != "storage_buffer")
                {
                    diagnostics = "Graph buffer '" + buffer.source +
                        "' must be a supported transient or persistent storage buffer";
                    return false;
                }
                buffer.usage = R5RenderGraphBufferStorage;
                if (output.type.starts_with("draw_stream<"))
                    buffer.usage |= R5RenderGraphBufferIndirect;
                candidate.buffers.push_back(std::move(buffer));
                continue;
            }
            if (!output.type.starts_with("image2d<"))
                continue;
            R5RenderGraphImageResourcePlan image;
            image.source = node.id + "." + output.name;
            image.type = output.type;
            if (output.type == "image2d<scene_color>" ||
                output.type == "image2d<display_color>" ||
                output.type == "image2d<gbuffer_albedo>" ||
                output.type == "image2d<gbuffer_normal>" ||
                output.type == "image2d<gbuffer_material>" ||
                output.type == "image2d<depth>")
            {
                const bool frame_extent = output.extent.empty() ||
                    output.extent == "frame";
                const bool fixed_depth_extent =
                    output.type == "image2d<depth>" &&
                    parse_fixed_extent(output.extent, image.extent);
                const bool persistent = output.lifetime == "persistent";
                if (persistent ? !fixed_depth_extent :
                        output.lifetime != "transient" ||
                            (!frame_extent && !fixed_depth_extent))
                {
                    diagnostics = "Graph image '" + image.source +
                        "' must use a supported transient extent, or a fixed one "
                        "for a persistent depth image";
                    return false;
                }
                // display_color clamps every blend, as R4's rt_Generic_0 does.
                image.format = output.type == "image2d<scene_color>" ?
                    R5RenderGraphImageFormat::Rgba16Float :
                    output.type == "image2d<gbuffer_normal>" ?
                    R5RenderGraphImageFormat::Rg16Float :
                    output.type == "image2d<depth>" ?
                    R5RenderGraphImageFormat::D32Float :
                    R5RenderGraphImageFormat::Rgba8Unorm;
                image.lifetime = persistent ?
                    R5RenderGraphImageLifetime::Persistent :
                    R5RenderGraphImageLifetime::Transient;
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
            const bool depth =
                image.format == R5RenderGraphImageFormat::D32Float;
            if (!output.binding || output.binding->resource_class !=
                    (depth ? "depth_attachment" : "color_attachment"))
            {
                diagnostics = "Graph image '" + image.source +
                    "' must be produced as its declared attachment class";
                return false;
            }
            image.usage = depth ? R5RenderGraphImageDepthAttachment :
                                  R5RenderGraphImageColorAttachment;
            candidate.images.push_back(std::move(image));
        }
    }

    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        const R5RenderGraphNodeLayout* physical =
            node_layout(layout, node.id);
        if (!physical && std::ranges::any_of(node.inputs, [](const auto& input) {
                return !input.binding ||
                    input.binding->resource_class != "color_attachment";
            }))
        {
            diagnostics = "Live node '" + node.id +
                "' has no lowered Vulkan layout";
            return false;
        }
        for (const R5RenderGraphInput& input : node.inputs)
        {
            if (buffer_type(input.type))
            {
                R5RenderGraphBufferResourcePlan* buffer =
                    buffer_resource(candidate, input.source);
                if (!buffer && input.source.starts_with("builtin."))
                {
                    candidate.buffers.push_back({input.source, input.type,
                        R5RenderGraphBufferLifetime::External,
                        R5RenderGraphBufferStorage, 0, 0});
                    buffer = &candidate.buffers.back();
                }
                if (buffer && input.binding &&
                    input.binding->resource_class == "device_address")
                {
                    continue;
                }
                if (!buffer || !input.binding ||
                    input.binding->resource_class != "storage_buffer")
                {
                    diagnostics = "Graph buffer input '" + node.id + "." +
                        input.name + "' has no storage-buffer resource";
                    return false;
                }
                std::uint32_t descriptor_set = 0;
                const R5RenderGraphDescriptorBindingLayout* binding =
                    descriptor_binding(layout, physical, input.source,
                        input.name, descriptor_set);
                if (!binding ||
                    binding->kind != R5SpirvDescriptorKind::StorageBuffer)
                {
                    diagnostics = "Graph buffer input '" + node.id + "." +
                        input.name + "' has no matching Vulkan descriptor";
                    return false;
                }
                candidate.buffer_descriptors.push_back({
                    descriptor_set == 2 ? node.id : std::string{},
                    input.source, binding->binding,
                    R5SpirvDescriptorKind::StorageBuffer, descriptor_set});
                continue;
            }
            R5RenderGraphImageResourcePlan* image =
                image_resource(candidate, input.source);
            if (!image && input.source.starts_with("builtin.") &&
                (input.type.starts_with("image2d<") ||
                    input.type.starts_with("texture2d<") ||
                    input.type.starts_with("texture2d_array<") ||
                    input.type.starts_with("texture3d<") ||
                    input.type.starts_with("texture_cube<")))
            {
                if (input.type != "image2d<scene_color>" &&
                    input.type != "texture2d<environment>" &&
                    input.type != "texture2d_array<environment>" &&
                    input.type != "texture3d<environment>" &&
                    input.type != "texture_cube<environment>")
                {
                    diagnostics = "Graph builtin image '" + input.source +
                        "' uses unsupported type '" + input.type + "'";
                    return false;
                }
                candidate.images.push_back({input.source, input.type,
                    input.type != "image2d<scene_color>" ?
                        R5RenderGraphImageFormat::ExternalSampled :
                        R5RenderGraphImageFormat::Rgba16Float,
                    R5RenderGraphImageLifetime::External, 0});
                image = &candidate.images.back();
            }
            if (!image)
                continue;
            if (image->format == R5RenderGraphImageFormat::ExternalPresent)
            {
                diagnostics = "External present image '" + input.source +
                    "' cannot be consumed inside the graph";
                return false;
            }
            if (input.binding &&
                input.binding->resource_class == "depth_attachment")
            {
                if (node.kind != R5RenderGraphNodeKind::Graphics ||
                    (input.access != "read" && input.access != "read_write") ||
                    image->format != R5RenderGraphImageFormat::D32Float ||
                    !input.binding->visibility.empty())
                {
                    diagnostics = "Graph depth input '" + node.id + "." +
                        input.name + "' must be a graphics-only read attachment";
                    return false;
                }
                image->usage |= R5RenderGraphImageDepthAttachment;
                continue;
            }
            if (input.binding &&
                input.binding->resource_class == "color_attachment")
            {
                if (node.kind != R5RenderGraphNodeKind::Graphics ||
                    input.access != "read_write" ||
                    image->lifetime != R5RenderGraphImageLifetime::Transient ||
                    image->format == R5RenderGraphImageFormat::D32Float)
                {
                    diagnostics = "Graph color input '" + node.id + "." +
                        input.name +
                        "' must continue a transient color image with read_write access in a graphics node";
                    return false;
                }
                continue;
            }
            if (!input.binding ||
                (input.binding->resource_class != "sampled_image" &&
                    input.binding->resource_class != "storage_image"))
            {
                diagnostics = "Graph image input '" + node.id + "." +
                    input.name +
                    "' must use sampled_image, storage_image, color_attachment, or depth_attachment";
                return false;
            }
            const bool builtin = input.source.starts_with("builtin.");
            const auto& descriptor_layout = builtin ?
                layout.shared_sets[0] : physical->local_set;
            const auto binding = std::ranges::find_if(
                descriptor_layout.bindings, [&](const auto& value) {
                    return value.semantic_source == input.source &&
                        (builtin || value.shader_resource_name == input.name);
                });
            if (binding == descriptor_layout.bindings.end())
            {
                diagnostics = "Graph image input '" + node.id + "." +
                    input.name + "' has no matching Vulkan descriptor";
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
                {builtin ? std::string{} : node.id, input.source,
                    binding->binding, expected, builtin ? 0U : 2U});
        }
        for (const R5RenderGraphOutput& output : node.outputs)
        {
            const std::string source = node.id + "." + output.name;
            if (!buffer_resource(candidate, source))
                continue;
            std::uint32_t descriptor_set = 0;
            const R5RenderGraphDescriptorBindingLayout* binding =
                descriptor_binding(layout, physical, source, output.name,
                    descriptor_set);
            if (!binding || descriptor_set != 2 ||
                binding->kind != R5SpirvDescriptorKind::StorageBuffer)
            {
                diagnostics = "Graph buffer output '" + source +
                    "' has no matching local Vulkan descriptor";
                return false;
            }
            candidate.buffer_descriptors.push_back({node.id, source,
                binding->binding, R5SpirvDescriptorKind::StorageBuffer, 2});
        }
        const bool indexed = node.work && node.work->operation == "draw_indexed_indirect";
        if (indexed || (node.work && node.work->operation == "draw_indirect"))
        {
            R5RenderGraphBufferResourcePlan* buffer =
                buffer_resource(candidate, node.work->source);
            if (!buffer || !node.work->type.starts_with("draw_stream<"))
            {
                diagnostics = "Graph indirect work for node '" + node.id +
                    "' has no draw-stream buffer";
                return false;
            }
            buffer->usage |= R5RenderGraphBufferIndirect;
            buffer->element_size = indexed ? sizeof(VkDrawIndexedIndirectCommand) :
                sizeof(VkDrawIndirectCommand);
            R5RenderGraphBufferResourcePlan* count_buffer =
                buffer_resource(candidate, node.work->count_source);
            if (!count_buffer ||
                count_buffer->type != "storage_buffer<uint>" ||
                count_buffer->element_size != sizeof(std::uint32_t) ||
                count_buffer->element_capacity != 1U)
            {
                diagnostics = "Graph counted indirect work for node '" +
                    node.id + "' has no single-element uint count buffer";
                return false;
            }
            count_buffer->usage |= R5RenderGraphBufferIndirect |
                R5RenderGraphBufferTransferDestination;
        }
    }
    // A shader also counts from zero if no draw uses the number.
    for (R5RenderGraphBufferResourcePlan& buffer : candidate.buffers)
    {
        if (buffer.lifetime == R5RenderGraphBufferLifetime::Transient && buffer.type == "storage_buffer<uint>")
            buffer.usage |= R5RenderGraphBufferTransferDestination;
    }

    // The nodes of a batch run at the same time, so they cannot share memory.
    const std::vector<R5RenderGraphNodeGroup> groups =
        r5_render_graph_groups(description, compiled);
    const auto set_lifetime = [&](auto& resource) {
        const auto uses = [&](const R5CompiledRenderGraphNode& compiled_node) {
            const R5RenderGraphNode& node =
                description.nodes[compiled_node.description_index];
            return (node.work && (node.work->source == resource.source ||
                                     node.work->count_source == resource.source)) ||
                std::ranges::any_of(node.inputs, [&](const R5RenderGraphInput& input) {
                    return input.source == resource.source; }) ||
                std::ranges::any_of(node.outputs, [&](const R5RenderGraphOutput& output) {
                    return node.id + "." + output.name == resource.source; });
        };
        const auto first = std::ranges::find_if(compiled.nodes, uses);
        const auto last = std::ranges::find_if(
            compiled.nodes | std::views::reverse, uses);
        if (first == compiled.nodes.end())
            return;
        const auto batch = [](const R5RenderGraphNodeGroup& group) { return group.batch; };
        const std::uint32_t first_batch = groups[first - compiled.nodes.begin()].batch;
        const std::uint32_t last_batch = groups[last.base() - compiled.nodes.begin() - 1].batch;
        resource.first_node = static_cast<std::uint32_t>(
            std::ranges::lower_bound(groups, first_batch, {}, batch) - groups.begin());
        resource.last_node = static_cast<std::uint32_t>(
            std::ranges::upper_bound(groups, last_batch, {}, batch) - groups.begin() - 1);
    };
    std::ranges::for_each(candidate.images, set_lifetime);
    std::ranges::for_each(candidate.buffers, set_lifetime);

    std::ranges::sort(candidate.images, {},
        &R5RenderGraphImageResourcePlan::source);
    std::ranges::sort(candidate.image_descriptors,
        [](const auto& left, const auto& right) {
            return std::tie(left.descriptor_set, left.node_id, left.binding,
                       left.source) <
                std::tie(right.descriptor_set, right.node_id, right.binding,
                       right.source);
        });
    candidate.image_descriptors.erase(
        std::ranges::unique(candidate.image_descriptors).begin(),
        candidate.image_descriptors.end());
    std::ranges::sort(candidate.buffers, {},
        &R5RenderGraphBufferResourcePlan::source);
    std::ranges::sort(candidate.buffer_descriptors,
        [](const auto& left, const auto& right) {
            return std::tie(left.descriptor_set, left.node_id, left.binding,
                       left.source) <
                std::tie(right.descriptor_set, right.node_id, right.binding,
                       right.source);
        });
    candidate.buffer_descriptors.erase(
        std::ranges::unique(candidate.buffer_descriptors).begin(),
        candidate.buffer_descriptors.end());
    plan = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
