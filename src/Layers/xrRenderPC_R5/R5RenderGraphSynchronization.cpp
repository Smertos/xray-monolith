#include "R5RenderGraphSynchronization.h"

#include <algorithm>
#include <map>
#include <optional>
#include <ranges>
#include <string_view>

namespace xray::render::r5
{
namespace
{
using Use = R5RenderGraphUse;

const R5RenderGraphImageResourcePlan* find_image(
    const R5RenderGraphResourcePlan& resources, std::string_view source)
{
    const auto found = std::ranges::find(
        resources.images, source, &R5RenderGraphImageResourcePlan::source);
    return found == resources.images.end() ? nullptr : &*found;
}

const R5RenderGraphBufferResourcePlan* find_buffer(
    const R5RenderGraphResourcePlan& resources, std::string_view source)
{
    const auto found = std::ranges::find(
        resources.buffers, source, &R5RenderGraphBufferResourcePlan::source);
    return found == resources.buffers.end() ? nullptr : &*found;
}

VkPipelineStageFlags2 shader_stages(
    const R5RenderGraphNode& node, const R5RenderGraphBinding& binding,
    std::string& diagnostics);

void add_buffer_use(std::vector<Use>& uses, Use use)
{
    const auto existing = std::ranges::find(uses, use.source, &Use::source);
    if (existing == uses.end())
        uses.push_back(std::move(use));
    else
        existing->add(use);
}

bool append_buffer_input_use(const R5RenderGraphNode& node,
    const R5RenderGraphInput& input, const R5RenderGraphResourcePlan& resources,
    std::vector<Use>& uses, std::string& diagnostics)
{
    if (!find_buffer(resources, input.source))
        return true;
    if (!input.binding || (input.binding->resource_class != "storage_buffer" &&
            input.binding->resource_class != "device_address"))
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
    Use use;
    use.source = input.source;
    use.reads = input.access != "write";
    use.writes = input.access != "read";
    use.stage_mask = stages;
    if (use.reads)
        use.access_mask |= VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    if (use.writes)
        use.access_mask |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    add_buffer_use(uses, std::move(use));
    return true;
}

bool append_buffer_output_use(const R5RenderGraphNode& node,
    const R5RenderGraphOutput& output, const R5RenderGraphResourcePlan& resources,
    std::vector<Use>& uses, std::string& diagnostics)
{
    const std::string source = node.id + "." + output.name;
    const R5RenderGraphBufferResourcePlan* buffer = find_buffer(resources, source);
    if (!buffer)
        return true;
    if (node.kind != R5RenderGraphNodeKind::Compute || !output.binding ||
        output.binding->resource_class != "storage_buffer")
    {
        diagnostics = "Graph buffer output '" + source +
            "' is not a compute storage buffer";
        return false;
    }
    const bool counter = (buffer->usage & R5RenderGraphBufferTransferDestination) != 0;
    const bool persistent = buffer->lifetime == R5RenderGraphBufferLifetime::Persistent;
    add_buffer_use(uses, {source, counter || persistent, true,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT |
            ((counter || persistent) ?
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT : 0)});
    return true;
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

bool add_use(std::vector<Use>& uses, Use use,
    const R5RenderGraphNode& node, std::string& diagnostics)
{
    const auto existing = std::ranges::find(uses, use.source, &Use::source);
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
    existing->add(use);
    return true;
}

bool append_input_use(const R5RenderGraphNode& node,
    const R5RenderGraphInput& input, const R5RenderGraphResourcePlan& resources,
    std::vector<Use>& uses, std::string& diagnostics)
{
    const R5RenderGraphImageResourcePlan* image = find_image(resources, input.source);
    if (!image)
        return true;
    if (!input.binding)
    {
        diagnostics = "Graph image input '" + node.id + "." + input.name +
            "' has no binding";
        return false;
    }
    Use use;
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
            image->format == R5RenderGraphImageFormat::D32Float);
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
    const R5RenderGraphOutput& output, const R5RenderGraphResourcePlan& resources,
    std::vector<Use>& uses, std::string& diagnostics)
{
    const std::string source = node.id + "." + output.name;
    if (!find_image(resources, source))
        return true;
    if (node.kind != R5RenderGraphNodeKind::Graphics || !output.binding ||
        (output.binding->resource_class != "color_attachment" &&
            output.binding->resource_class != "depth_attachment"))
    {
        diagnostics = "Graph image output '" + source +
            "' is not a graphics color attachment";
        return false;
    }
    Use use;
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

bool collect_uses(const R5RenderGraphNode& node, const R5RenderGraphResourcePlan& resources,
    R5RenderGraphNodeUses& uses, std::string& diagnostics)
{
    for (const R5RenderGraphInput& input : node.inputs)
    {
        if (!append_input_use(node, input, resources, uses.images, diagnostics) ||
            !append_buffer_input_use(node, input, resources, uses.buffers, diagnostics))
            return false;
    }
    for (const R5RenderGraphOutput& output : node.outputs)
    {
        if (!append_output_use(node, output, resources, uses.images, diagnostics) ||
            !append_buffer_output_use(node, output, resources, uses.buffers, diagnostics))
            return false;
    }
    if (!node.work || (node.work->operation != "draw_indirect" &&
            node.work->operation != "draw_indexed_indirect"))
        return true;
    for (const std::string& source : {node.work->source, node.work->count_source})
    {
        if (!find_buffer(resources, source))
        {
            diagnostics = "Graph indirect work for node '" + node.id + "' has no planned buffer '" +
                source + "'";
            return false;
        }
        add_buffer_use(uses.buffers, {source, true, false,
            VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT});
    }
    return true;
}

// The uses of a resource that need no barrier between them become one: those of a render
// pass, and then reads in a row. So the barrier after a write covers all its readers.
std::vector<Use> join_uses(std::vector<Use> uses)
{
    const auto join = [&uses](auto together) {
        std::vector<Use> joined;
        for (Use& use : uses)
        {
            if (joined.empty() || !together(joined.back(), use))
            {
                joined.push_back(std::move(use));
                continue;
            }
            Use& before = joined.back();
            // A pass that writes the depth has the layout for it from the beginning.
            if (use.writes && !before.writes)
                before.layout = use.layout;
            // It does not need what it has written itself.
            use.reads = use.reads && !before.writes;
            before.add(use);
        }
        uses = std::move(joined);
    };
    join([](const Use& before, const Use& use) { return before.last.pass == use.first.pass; });
    join([](const Use& before, const Use& use) {
        return !before.writes && !use.writes && before.layout == use.layout; });
    return uses;
}
bool plan_synchronization(const R5RenderGraphUses& analysis,
    std::span<const std::uint8_t> active, R5RenderGraphSynchronizationPlan& plan,
    std::string& diagnostics)
{
    const bool all_run = std::ranges::all_of(active, [](std::uint8_t runs) { return runs != 0; });
    R5RenderGraphSynchronizationPlan candidate;
    std::map<std::string, std::vector<Use>> image_uses;
    std::map<std::string, std::vector<Use>> buffer_uses;
    // All barriers of a batch are at its first node.
    std::vector<std::size_t> first_nodes;
    std::optional<std::uint32_t> last_batch;
    for (std::size_t index = 0; index != analysis.nodes.size(); ++index)
    {
        if (!active[index])
            continue;
        const R5RenderGraphNodeUses& node = analysis.nodes[index];
        if (last_batch != node.group.batch)
            first_nodes.push_back(candidate.nodes.size());
        last_batch = node.group.batch;
        const R5RenderGraphNodeGroup group = {
            static_cast<std::uint32_t>(first_nodes.size() - 1), node.group.pass};
        candidate.nodes.push_back({.node_id = node.node_id, .pass = group.pass});
        const auto keep = [&](const std::vector<Use>& found, std::map<std::string, std::vector<Use>>& all) {
            for (Use use : found)
            {
                use.first = use.last = group;
                all[use.source].push_back(std::move(use));
            }
        };
        keep(node.images, image_uses);
        keep(node.buffers, buffer_uses);
    }

    // If the node that writes it does not run, nothing depends on the contents.
    const auto not_produced = [&](const std::string& source, const Use& use) {
        if (!use.reads || !all_run)
            return false;
        diagnostics = "Graph node '" + candidate.nodes[first_nodes[use.first.batch]].node_id +
            "', or one beside it, reads '" + source + "' before it is produced";
        return true;
    };
    // The frame before, or another resource in this one, used the same memory. Its contents
    // are gone.
    const auto reuse_memory = [&](const Use& use) {
        R5RenderGraphMemoryReusePlan& reuse =
            candidate.nodes[first_nodes[use.first.batch]].memory_reuse;
        reuse.source_access_mask = analysis.earlier_writes;
        reuse.destination_stage_mask |= use.stage_mask;
        reuse.destination_access_mask |= use.access_mask;
    };
    // Right after the batch of the use before, together with other barriers for it.
    const auto node_after = [&](const Use& before, const Use& use)
        -> R5RenderGraphNodeSynchronizationPlan* {
        if (before.last.batch >= use.first.batch)
        {
            diagnostics = "Graph nodes use '" + use.source + "' differently at the same time";
            return nullptr;
        }
        return &candidate.nodes[first_nodes[before.last.batch + 1]];
    };

    for (auto& [source, all_uses] : image_uses)
    {
        const R5RenderGraphImageResourcePlan& image = *find_image(analysis.resources, source);
        const std::vector<Use> uses = join_uses(std::move(all_uses));
        const bool persistent = image.lifetime == R5RenderGraphImageLifetime::Persistent;
        const bool present = image.format == R5RenderGraphImageFormat::ExternalPresent;
        const VkImageLayout kept_layout = r5_render_graph_sampled_layout(
            image.format == R5RenderGraphImageFormat::D32Float);
        const auto barrier = [&source](const Use& before, const Use& use) {
            return R5RenderGraphImageBarrierPlan{source, before.stage_mask, before.access_mask,
                use.stage_mask, use.access_mask, before.layout, use.layout};
        };
        const Use& first = uses.front();
        Use before{.source = source, .stage_mask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
            .access_mask = analysis.earlier_writes};
        if (image.lifetime == R5RenderGraphImageLifetime::Transient)
        {
            if (not_produced(source, first))
                return false;
            reuse_memory(first);
        }
        else if (persistent)
        {
            // Every frame leaves the image in this layout, and may have ended in any use.
            before.layout = kept_layout;
        }
        else if (!present)
        {
            const bool written = image.format != R5RenderGraphImageFormat::ExternalSampled;
            before.layout = kept_layout;
            before.stage_mask = written ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : 0;
            before.access_mask = written ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : 0;
        }
        else
        {
            if (not_produced(source, first))
                return false;
            before.stage_mask = VK_PIPELINE_STAGE_2_NONE;
            before.access_mask = VK_ACCESS_2_NONE;
        }
        if (before.access_mask != 0 || before.layout != first.layout || first.writes)
        {
            // Transient memory still belongs to another image before this batch.
            candidate.nodes[first_nodes[persistent ? 0 : first.first.batch]]
                .image_barriers.push_back(barrier(before, first));
        }
        const Use* last_write = nullptr;
        for (std::size_t index = 1; index != uses.size(); ++index)
        {
            before = uses[index - 1];
            if (before.writes)
                last_write = &uses[index - 1];
            else if (last_write && before.layout != uses[index].layout)
            {
                // A new layout also changes what was written.
                before.stage_mask |= last_write->stage_mask;
                before.access_mask |= last_write->access_mask;
            }
            R5RenderGraphNodeSynchronizationPlan* node = node_after(before, uses[index]);
            if (!node)
                return false;
            node->image_barriers.push_back(barrier(before, uses[index]));
        }
        const VkImageLayout final_layout =
            persistent ? kept_layout : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        if ((persistent || present) && uses.back().layout != final_layout)
        {
            candidate.final_image_barriers.push_back(barrier(uses.back(),
                {.source = source, .layout = final_layout}));
        }
    }

    for (auto& [source, all_uses] : buffer_uses)
    {
        const R5RenderGraphBufferResourcePlan& buffer = *find_buffer(analysis.resources, source);
        const std::vector<Use> uses = join_uses(std::move(all_uses));
        const auto barrier = [&source](const Use& before, const Use& use) {
            return R5RenderGraphBufferBarrierPlan{source, before.stage_mask, before.access_mask,
                use.stage_mask, use.access_mask};
        };
        const Use& first = uses.front();
        // The CPU fills an external buffer before it submits the frame, and the submission
        // makes that visible to all of its commands.
        if (buffer.lifetime != R5RenderGraphBufferLifetime::External)
        {
            Use before{.source = source, .stage_mask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                .access_mask = analysis.earlier_writes};
            std::size_t batch = 0;
            if ((buffer.usage & R5RenderGraphBufferTransferDestination) != 0)
            {
                before.stage_mask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
                before.access_mask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            }
            else if (buffer.lifetime == R5RenderGraphBufferLifetime::Transient)
            {
                if (not_produced(source, first))
                    return false;
                reuse_memory(first);
                batch = first.first.batch;
            }
            candidate.nodes[first_nodes[batch]].buffer_barriers.push_back(barrier(before, first));
        }
        for (std::size_t index = 1; index != uses.size(); ++index)
        {
            R5RenderGraphNodeSynchronizationPlan* node = node_after(uses[index - 1], uses[index]);
            if (!node)
                return false;
            node->buffer_barriers.push_back(barrier(uses[index - 1], uses[index]));
        }
    }
    plan = std::move(candidate);
    return true;
}
} // namespace

bool build_r5_render_graph_synchronization_plan(
    const R5RenderGraphDescription& description,
    const R5CompiledRenderGraph& compiled,
    const R5RenderGraphResourcePlan& resources,
    R5RenderGraphSynchronizationPlan& plan, std::string& diagnostics)
{
    diagnostics.clear();
    auto analysis = std::make_shared<R5RenderGraphUses>();
    if (compiled.barriers == R5RenderGraphBarriers::Flush)
        analysis->earlier_writes = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    analysis->resources.images = resources.images;
    analysis->resources.buffers = resources.buffers;
    const std::vector<R5RenderGraphNodeGroup> groups =
        r5_render_graph_groups(description, compiled);
    for (std::size_t index = 0; index != compiled.nodes.size(); ++index)
    {
        if (compiled.nodes[index].description_index >= description.nodes.size())
        {
            diagnostics = "Compiled render-graph node index is invalid";
            return false;
        }
        const R5RenderGraphNode& node =
            description.nodes[compiled.nodes[index].description_index];
        R5RenderGraphNodeUses& uses = analysis->nodes.emplace_back();
        uses.node_id = node.id;
        uses.group = groups[index];
        if (!collect_uses(node, resources, uses, diagnostics))
            return false;
    }
    R5RenderGraphSynchronizationPlan candidate;
    if (!plan_synchronization(*analysis, std::vector<std::uint8_t>(analysis->nodes.size(), 1),
            candidate, diagnostics))
        return false;
    candidate.uses = std::move(analysis);
    plan = std::move(candidate);
    return true;
}

bool r5_synchronize_active_nodes(const R5RenderGraphUses& uses,
    std::span<const std::uint8_t> active, R5RenderGraphSynchronizationPlan& plan,
    std::string& diagnostics)
{
    diagnostics.clear();
    return plan_synchronization(uses, active, plan, diagnostics);
}
} // namespace xray::render::r5
