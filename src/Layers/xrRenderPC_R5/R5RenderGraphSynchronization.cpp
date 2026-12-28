#ifdef XR_MODULES
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.r5.pure3;
#endif
#ifndef XR_MODULES
#include "R5RenderGraphSynchronization.h"
#endif

#include <algorithm>
#include <ranges>
#include <string_view>

namespace xray::render::r5
{
namespace
{
struct ImageState
{
    std::string source;
    R5RenderGraphImageLifetime lifetime =
        R5RenderGraphImageLifetime::Transient;
    R5RenderGraphImageFormat format = R5RenderGraphImageFormat::Rgba16Float;
    bool produced = false;
    bool wrote = false;
    VkPipelineStageFlags2 stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access_mask = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 last_write_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 last_write_access_mask = VK_ACCESS_2_NONE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
};

struct ImageUse
{
    std::string source;
    bool reads = false;
    bool writes = false;
    VkPipelineStageFlags2 stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access_mask = VK_ACCESS_2_NONE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
};

struct BufferState
{
    std::string source;
    std::uint32_t usage = 0;
    R5RenderGraphBufferLifetime lifetime =
        R5RenderGraphBufferLifetime::Transient;
    bool produced = false;
    bool wrote = false;
    VkPipelineStageFlags2 stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access_mask = VK_ACCESS_2_NONE;
};

struct BufferUse
{
    std::string source;
    bool reads = false;
    bool writes = false;
    VkPipelineStageFlags2 stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access_mask = VK_ACCESS_2_NONE;
};

ImageState* find_state(std::vector<ImageState>& states,
    std::string_view source)
{
    const auto found = std::ranges::find(states, source, &ImageState::source);
    return found == states.end() ? nullptr : &*found;
}

BufferState* find_buffer_state(std::vector<BufferState>& states,
    std::string_view source)
{
    const auto found = std::ranges::find(states, source, &BufferState::source);
    return found == states.end() ? nullptr : &*found;
}

VkPipelineStageFlags2 shader_stages(
    const R5RenderGraphNode& node, const R5RenderGraphBinding& binding,
    std::string& diagnostics);

bool add_buffer_use(std::vector<BufferUse>& uses, BufferUse use)
{
    const auto existing = std::ranges::find(
        uses, use.source, &BufferUse::source);
    if (existing == uses.end())
    {
        uses.push_back(std::move(use));
        return true;
    }
    existing->reads = existing->reads || use.reads;
    existing->writes = existing->writes || use.writes;
    existing->stage_mask |= use.stage_mask;
    existing->access_mask |= use.access_mask;
    return true;
}

bool append_buffer_input_use(const R5RenderGraphNode& node,
    const R5RenderGraphInput& input, std::vector<BufferState>& states,
    std::vector<BufferUse>& uses, std::string& diagnostics)
{
    if (!find_buffer_state(states, input.source))
        return true;
    if (!input.binding || input.binding->resource_class != "storage_buffer")
    {
        diagnostics = "Graph buffer input '" + node.id + "." + input.name +
            "' has no storage-buffer binding";
        return false;
    }
    const VkPipelineStageFlags2 stages =
        shader_stages(node, *input.binding, diagnostics);
    if (stages == VK_PIPELINE_STAGE_2_NONE)
        return false;
    if (input.access != "read" && input.access != "write" &&
        input.access != "read_write")
    {
        diagnostics = "Graph buffer input '" + node.id + "." + input.name +
            "' has unsupported access '" + input.access + "'";
        return false;
    }
    BufferUse use;
    use.source = input.source;
    use.reads = input.access != "write";
    use.writes = input.access != "read";
    use.stage_mask = stages;
    if (use.reads)
        use.access_mask |= VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    if (use.writes)
        use.access_mask |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    return add_buffer_use(uses, std::move(use));
}

bool append_buffer_output_use(const R5RenderGraphNode& node,
    const R5RenderGraphOutput& output, std::vector<BufferState>& states,
    std::vector<BufferUse>& uses, std::string& diagnostics)
{
    const std::string source = node.id + "." + output.name;
    if (!find_buffer_state(states, source))
        return true;
    if (node.kind != R5RenderGraphNodeKind::Compute || !output.binding ||
        output.binding->resource_class != "storage_buffer")
    {
        diagnostics = "Graph buffer output '" + source +
            "' is not a compute storage buffer";
        return false;
    }
    const BufferState* state = find_buffer_state(states, source);
    const bool counter = state &&
        (state->usage & R5RenderGraphBufferTransferDestination) != 0;
    const bool persistent = state &&
        state->lifetime == R5RenderGraphBufferLifetime::Persistent;
    return add_buffer_use(uses, {source, counter || persistent, true,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT |
            ((counter || persistent) ?
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT : 0)});
}

VkPipelineStageFlags2 shader_stages(
    const R5RenderGraphNode& node, const R5RenderGraphBinding& binding,
    std::string& diagnostics)
{
    VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_NONE;
    for (const std::string& visibility : binding.visibility)
    {
        if (visibility == "vertex")
            stages |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
        else if (visibility == "fragment")
            stages |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        else if (visibility == "compute")
            stages |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    }
    const bool valid_graphics = node.kind == R5RenderGraphNodeKind::Graphics &&
        (stages & VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT) == 0;
    const bool valid_compute = node.kind == R5RenderGraphNodeKind::Compute &&
        stages == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    if (stages == VK_PIPELINE_STAGE_2_NONE ||
        (!valid_graphics && !valid_compute))
    {
        diagnostics = "Graph node '" + node.id +
            "' has shader visibility incompatible with its node kind";
        return VK_PIPELINE_STAGE_2_NONE;
    }
    return stages;
}

bool add_use(std::vector<ImageUse>& uses, ImageUse use,
    const R5RenderGraphNode& node, std::string& diagnostics)
{
    const auto existing = std::ranges::find(
        uses, use.source, &ImageUse::source);
    if (existing == uses.end())
    {
        uses.push_back(std::move(use));
        return true;
    }
    if (existing->layout != use.layout)
    {
        diagnostics = "Graph node '" + node.id + "' uses image '" +
            use.source + "' with incompatible layouts";
        return false;
    }
    existing->reads = existing->reads || use.reads;
    existing->writes = existing->writes || use.writes;
    existing->stage_mask |= use.stage_mask;
    existing->access_mask |= use.access_mask;
    return true;
}

bool append_input_use(const R5RenderGraphNode& node,
    const R5RenderGraphInput& input, std::vector<ImageState>& states,
    std::vector<ImageUse>& uses, std::string& diagnostics)
{
    const ImageState* state = find_state(states, input.source);
    if (!state)
        return true;
    if (!input.binding)
    {
        diagnostics = "Graph image input '" + node.id + "." + input.name +
            "' has no binding";
        return false;
    }
    ImageUse use;
    use.source = input.source;
    if (input.binding->resource_class == "depth_attachment")
    {
        if (node.kind != R5RenderGraphNodeKind::Graphics ||
            (input.access != "read" && input.access != "read_write") ||
            !input.binding->visibility.empty())
        {
            diagnostics = "Graph depth input '" + node.id + "." +
                input.name + "' must be a graphics-only read attachment";
            return false;
        }
        use.reads = true;
        use.writes = input.access == "read_write";
        use.stage_mask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        use.access_mask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
            (use.writes ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : 0);
        use.layout = use.writes ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL :
            VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL;
    }
    else if (input.binding->resource_class == "color_attachment")
    {
        if (node.kind != R5RenderGraphNodeKind::Graphics ||
            input.access != "read_write")
        {
            diagnostics = "Graph color input '" + node.id + "." +
                input.name + "' must be a graphics read_write attachment";
            return false;
        }
        use.reads = true;
        use.writes = true;
        use.stage_mask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        use.access_mask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        use.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    else if (input.binding->resource_class == "sampled_image")
    {
        const VkPipelineStageFlags2 stages =
            shader_stages(node, *input.binding, diagnostics);
        if (stages == VK_PIPELINE_STAGE_2_NONE)
            return false;
        use.stage_mask = stages;
        if (input.access != "read")
        {
            diagnostics = "Graph sampled image input '" + node.id + "." +
                input.name + "' must use read access";
            return false;
        }
        use.reads = true;
        use.access_mask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        use.layout = r5_render_graph_sampled_layout(
            state->format == R5RenderGraphImageFormat::D32Float);
    }
    else if (input.binding->resource_class == "storage_image")
    {
        const VkPipelineStageFlags2 stages =
            shader_stages(node, *input.binding, diagnostics);
        if (stages == VK_PIPELINE_STAGE_2_NONE)
            return false;
        use.stage_mask = stages;
        if (input.access != "read" && input.access != "write" &&
            input.access != "read_write")
        {
            diagnostics = "Graph storage image input '" + node.id + "." +
                input.name + "' has unsupported access '" + input.access +
                "'";
            return false;
        }
        use.reads = input.access != "write";
        use.writes = input.access != "read";
        if (use.reads)
            use.access_mask |= VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
        if (use.writes)
            use.access_mask |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        use.layout = VK_IMAGE_LAYOUT_GENERAL;
    }
    else
    {
        diagnostics = "Graph image input '" + node.id + "." + input.name +
            "' has unsupported binding class '" +
            input.binding->resource_class + "'";
        return false;
    }
    return add_use(uses, std::move(use), node, diagnostics);
}

bool append_output_use(const R5RenderGraphNode& node,
    const R5RenderGraphOutput& output, std::vector<ImageState>& states,
    std::vector<ImageUse>& uses, std::string& diagnostics)
{
    const std::string source = node.id + "." + output.name;
    if (!find_state(states, source))
        return true;
    if (node.kind != R5RenderGraphNodeKind::Graphics || !output.binding ||
        (output.binding->resource_class != "color_attachment" &&
            output.binding->resource_class != "depth_attachment"))
    {
        diagnostics = "Graph image output '" + source +
            "' is not a graphics color attachment";
        return false;
    }
    ImageUse use;
    use.source = source;
    use.reads = output.binding->load_operation == "load";
    use.writes = true;
    const bool depth =
        output.binding->resource_class == "depth_attachment";
    use.stage_mask = depth ?
        (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT) :
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    use.access_mask = depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT :
                              VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    if (use.reads)
    {
        use.access_mask |= depth ?
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT :
            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    }
    use.layout = depth ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL :
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    return add_use(uses, std::move(use), node, diagnostics);
}

R5RenderGraphImageBarrierPlan barrier(
    const ImageState& state, const ImageUse& use)
{
    const bool layout_transition = state.layout != use.layout;
    return {
        .source = state.source,
        .source_stage_mask = state.stage_mask |
            (layout_transition ? state.last_write_stage_mask : 0),
        .source_access_mask = state.access_mask |
            (layout_transition ? state.last_write_access_mask : 0),
        .destination_stage_mask = use.stage_mask,
        .destination_access_mask = use.access_mask,
        .old_layout = state.layout,
        .new_layout = use.layout,
    };
}
} // namespace

bool build_r5_render_graph_synchronization_plan(
    const R5RenderGraphDescription& description,
    const R5CompiledRenderGraph& compiled,
    const R5RenderGraphResourcePlan& resources,
    R5RenderGraphSynchronizationPlan& plan, std::string& diagnostics)
{
    diagnostics.clear();
    R5RenderGraphSynchronizationPlan candidate;
    std::vector<ImageState> states;
    states.reserve(resources.images.size());
    for (const R5RenderGraphImageResourcePlan& image : resources.images)
    {
        ImageState state;
        state.source = image.source;
        state.lifetime = image.lifetime;
        state.format = image.format;
        if (image.lifetime == R5RenderGraphImageLifetime::External &&
            image.format != R5RenderGraphImageFormat::ExternalPresent)
        {
            state.produced = true;
            state.wrote = image.format !=
                R5RenderGraphImageFormat::ExternalSampled;
            state.stage_mask = state.wrote ?
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT :
                VK_PIPELINE_STAGE_2_NONE;
            state.access_mask = state.wrote ?
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_NONE;
            state.last_write_stage_mask = state.wrote ? state.stage_mask :
                VK_PIPELINE_STAGE_2_NONE;
            state.last_write_access_mask = state.wrote ? state.access_mask :
                VK_ACCESS_2_NONE;
            state.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        else if (image.lifetime == R5RenderGraphImageLifetime::Persistent)
        {
            // Every frame leaves the image in this layout, and may have ended
            // in any use of it.
            state.produced = true;
            state.wrote = true;
            state.stage_mask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            state.access_mask = VK_ACCESS_2_MEMORY_READ_BIT |
                VK_ACCESS_2_MEMORY_WRITE_BIT;
            state.layout = r5_render_graph_sampled_layout(
                image.format == R5RenderGraphImageFormat::D32Float);
        }
        else if (image.lifetime == R5RenderGraphImageLifetime::Transient)
        {
            // The previous frame, or another image earlier in this one, used the
            // same memory. Its contents are gone, so the layout stays undefined.
            state.stage_mask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            state.access_mask = VK_ACCESS_2_MEMORY_READ_BIT |
                VK_ACCESS_2_MEMORY_WRITE_BIT;
        }
        states.push_back(std::move(state));
    }
    std::ranges::sort(states, {}, &ImageState::source);
    std::vector<BufferState> buffer_states;
    buffer_states.reserve(resources.buffers.size());
    for (const R5RenderGraphBufferResourcePlan& buffer : resources.buffers)
    {
        BufferState state;
        state.source = buffer.source;
        state.usage = buffer.usage;
        state.lifetime = buffer.lifetime;
        if (buffer.lifetime == R5RenderGraphBufferLifetime::External)
        {
            state.produced = true;
            state.wrote = true;
            state.stage_mask = VK_PIPELINE_STAGE_2_HOST_BIT;
            state.access_mask = VK_ACCESS_2_HOST_WRITE_BIT;
        }
        else if ((buffer.usage &
                     R5RenderGraphBufferTransferDestination) != 0)
        {
            state.produced = true;
            state.wrote = true;
            state.stage_mask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            state.access_mask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        }
        else if (buffer.lifetime == R5RenderGraphBufferLifetime::Persistent)
        {
            state.produced = true;
            state.wrote = true;
            // The shared allocation can end a frame in a graphics read.
            // Synchronize all previous-frame uses before compute overwrites it.
            state.stage_mask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            state.access_mask = VK_ACCESS_2_MEMORY_READ_BIT |
                VK_ACCESS_2_MEMORY_WRITE_BIT;
        }
        else
        {
            // Shares its memory in the same way as a transient image.
            state.stage_mask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            state.access_mask = VK_ACCESS_2_MEMORY_READ_BIT |
                VK_ACCESS_2_MEMORY_WRITE_BIT;
        }
        buffer_states.push_back(std::move(state));
    }
    std::ranges::sort(buffer_states, {}, &BufferState::source);

    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        if (compiled_node.description_index >= description.nodes.size())
        {
            diagnostics = "Compiled render-graph node index is invalid";
            return false;
        }
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        R5RenderGraphNodeSynchronizationPlan node_plan;
        node_plan.node_id = node.id;
        std::vector<ImageUse> uses;
        std::vector<BufferUse> buffer_uses;
        for (const R5RenderGraphInput& input : node.inputs)
        {
            if (!append_input_use(node, input, states, uses, diagnostics) ||
                !append_buffer_input_use(node, input, buffer_states,
                    buffer_uses, diagnostics))
                return false;
        }
        for (const R5RenderGraphOutput& output : node.outputs)
        {
            if (!append_output_use(node, output, states, uses, diagnostics) ||
                !append_buffer_output_use(node, output, buffer_states,
                    buffer_uses, diagnostics))
                return false;
        }
        if (node.work && node.work->operation == "draw_indirect")
        {
            if (!find_buffer_state(buffer_states, node.work->source))
            {
                diagnostics = "Graph indirect work for node '" + node.id +
                    "' has no planned buffer";
                return false;
            }
            add_buffer_use(buffer_uses, {node.work->source, true, false,
                VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT});
            if (!find_buffer_state(buffer_states, node.work->count_source))
            {
                diagnostics = "Graph indirect count work for node '" +
                    node.id + "' has no planned buffer";
                return false;
            }
            add_buffer_use(buffer_uses, {node.work->count_source, true, false,
                VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT});
        }
        std::ranges::sort(uses, {}, &ImageUse::source);
        for (const ImageUse& use : uses)
        {
            ImageState* state = find_state(states, use.source);
            if (!state)
                continue;
            if (use.reads && !state->produced)
            {
                diagnostics = "Graph node '" + node.id + "' reads image '" +
                    use.source + "' before it is produced";
                return false;
            }
            if (state->lifetime == R5RenderGraphImageLifetime::Transient && !state->produced)
            {
                node_plan.memory_reuse.destination_stage_mask |= use.stage_mask;
                node_plan.memory_reuse.destination_access_mask |= use.access_mask;
            }
            const bool hazard = state->wrote || use.writes;
            const bool initialized_external_sampled_read =
                state->lifetime == R5RenderGraphImageLifetime::External &&
                state->format == R5RenderGraphImageFormat::ExternalSampled &&
                state->produced && !state->wrote && use.reads && !use.writes &&
                state->stage_mask == VK_PIPELINE_STAGE_2_NONE &&
                state->access_mask == VK_ACCESS_2_NONE &&
                state->layout == use.layout;
            if (!initialized_external_sampled_read &&
                (hazard || state->layout != use.layout ||
                    state->stage_mask != use.stage_mask ||
                    state->access_mask != use.access_mask))
            {
                node_plan.image_barriers.push_back(barrier(*state, use));
            }
            if (use.writes)
            {
                state->produced = true;
                state->last_write_stage_mask = use.stage_mask;
                state->last_write_access_mask = use.access_mask;
            }
            state->wrote = use.writes;
            state->stage_mask = use.stage_mask;
            state->access_mask = use.access_mask;
            state->layout = use.layout;
        }
        std::ranges::sort(buffer_uses, {}, &BufferUse::source);
        for (const BufferUse& use : buffer_uses)
        {
            BufferState* state =
                find_buffer_state(buffer_states, use.source);
            if (!state)
                continue;
            if (use.reads && !state->produced)
            {
                diagnostics = "Graph node '" + node.id + "' reads buffer '" +
                    use.source + "' before it is produced";
                return false;
            }
            if (state->lifetime == R5RenderGraphBufferLifetime::Transient && !state->produced)
            {
                node_plan.memory_reuse.destination_stage_mask |= use.stage_mask;
                node_plan.memory_reuse.destination_access_mask |= use.access_mask;
            }
            if (state->wrote || use.writes ||
                state->stage_mask != use.stage_mask ||
                state->access_mask != use.access_mask)
            {
                node_plan.buffer_barriers.push_back({use.source,
                    state->stage_mask, state->access_mask, use.stage_mask,
                    use.access_mask});
            }
            if (use.writes)
                state->produced = true;
            state->wrote = use.writes;
            state->stage_mask = use.stage_mask;
            state->access_mask = use.access_mask;
        }
        candidate.nodes.push_back(std::move(node_plan));
    }

    for (const ImageState& state : states)
    {
        const bool persistent =
            state.lifetime == R5RenderGraphImageLifetime::Persistent;
        const VkImageLayout final_layout = persistent ?
            r5_render_graph_sampled_layout(
                state.format == R5RenderGraphImageFormat::D32Float) :
            VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        if ((!persistent &&
                (state.lifetime != R5RenderGraphImageLifetime::External ||
                    state.format != R5RenderGraphImageFormat::ExternalPresent)) ||
            !state.produced || state.layout == final_layout)
        {
            continue;
        }
        candidate.final_image_barriers.push_back({
            .source = state.source,
            .source_stage_mask = state.stage_mask,
            .source_access_mask = state.access_mask,
            .destination_stage_mask = VK_PIPELINE_STAGE_2_NONE,
            .destination_access_mask = VK_ACCESS_2_NONE,
            .old_layout = state.layout,
            .new_layout = final_layout,
        });
    }
    plan = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
