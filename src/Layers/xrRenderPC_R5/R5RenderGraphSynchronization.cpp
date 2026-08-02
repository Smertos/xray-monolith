#include "R5RenderGraphSynchronization.h"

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

ImageState* find_state(std::vector<ImageState>& states,
    std::string_view source)
{
    const auto found = std::ranges::find(states, source, &ImageState::source);
    return found == states.end() ? nullptr : &*found;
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
    if (!find_state(states, input.source))
        return true;
    if (!input.binding)
    {
        diagnostics = "Graph image input '" + node.id + "." + input.name +
            "' has no binding";
        return false;
    }
    const VkPipelineStageFlags2 stages =
        shader_stages(node, *input.binding, diagnostics);
    if (stages == VK_PIPELINE_STAGE_2_NONE)
        return false;

    ImageUse use;
    use.source = input.source;
    use.stage_mask = stages;
    if (input.binding->resource_class == "sampled_image")
    {
        if (input.access != "read")
        {
            diagnostics = "Graph sampled image input '" + node.id + "." +
                input.name + "' must use read access";
            return false;
        }
        use.reads = true;
        use.access_mask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        use.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    else if (input.binding->resource_class == "storage_image")
    {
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
        output.binding->resource_class != "color_attachment")
    {
        diagnostics = "Graph image output '" + source +
            "' is not a graphics color attachment";
        return false;
    }
    ImageUse use;
    use.source = source;
    use.reads = output.binding->load_operation == "load";
    use.writes = true;
    use.stage_mask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    use.access_mask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    if (use.reads)
        use.access_mask |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    use.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    return add_use(uses, std::move(use), node, diagnostics);
}

R5RenderGraphImageBarrierPlan barrier(
    const ImageState& state, const ImageUse& use)
{
    return {
        .source = state.source,
        .source_stage_mask = state.stage_mask,
        .source_access_mask = state.access_mask,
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
            state.wrote = true;
            state.stage_mask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            state.access_mask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            state.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        states.push_back(std::move(state));
    }
    std::ranges::sort(states, {}, &ImageState::source);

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
        for (const R5RenderGraphInput& input : node.inputs)
        {
            if (!append_input_use(node, input, states, uses, diagnostics))
                return false;
        }
        for (const R5RenderGraphOutput& output : node.outputs)
        {
            if (!append_output_use(node, output, states, uses, diagnostics))
                return false;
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
            const bool hazard = state->wrote || use.writes;
            if (hazard || state->layout != use.layout ||
                state->stage_mask != use.stage_mask ||
                state->access_mask != use.access_mask)
            {
                node_plan.image_barriers.push_back(barrier(*state, use));
            }
            if (use.writes)
                state->produced = true;
            state->wrote = use.writes;
            state->stage_mask = use.stage_mask;
            state->access_mask = use.access_mask;
            state->layout = use.layout;
        }
        candidate.nodes.push_back(std::move(node_plan));
    }

    for (const ImageState& state : states)
    {
        if (state.lifetime != R5RenderGraphImageLifetime::External ||
            state.format != R5RenderGraphImageFormat::ExternalPresent ||
            !state.produced || state.layout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR)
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
            .new_layout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        });
    }
    plan = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
