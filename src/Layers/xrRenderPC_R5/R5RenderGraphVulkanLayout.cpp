#include "R5RenderGraphVulkanLayout.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <type_traits>
#include <utility>

namespace xray::render::r5
{
namespace
{
constexpr std::size_t DescriptorKindCount = 6;

template <typename Handle>
std::uint64_t debug_handle(Handle handle) noexcept
{
    if constexpr (std::is_pointer_v<Handle>)
        return static_cast<std::uint64_t>(
            reinterpret_cast<std::uintptr_t>(handle));
    else
        return static_cast<std::uint64_t>(handle);
}

template <typename Handle>
void set_debug_name(const R5RenderGraphVulkanLayoutApi& api, VkDevice device,
    VkObjectType type, Handle handle, const std::string& name) noexcept
{
    if (!api.set_debug_utils_object_name || handle == VK_NULL_HANDLE ||
        name.empty())
    {
        return;
    }
    const VkDebugUtilsObjectNameInfoEXT info = {
        .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT,
        .objectType = type,
        .objectHandle = debug_handle(handle),
        .pObjectName = name.c_str(),
    };
    // Debug metadata must never make render-graph materialization fail.
    (void)api.set_debug_utils_object_name(device, &info);
}

std::string graph_debug_prefix(std::uint64_t generation)
{
    return "r5.rg.g" + std::to_string(generation);
}

std::size_t kind_index(R5SpirvDescriptorKind kind) noexcept
{
    return static_cast<std::size_t>(kind);
}

VkDescriptorType descriptor_type(R5SpirvDescriptorKind kind) noexcept
{
    switch (kind)
    {
    case R5SpirvDescriptorKind::Sampler: return VK_DESCRIPTOR_TYPE_SAMPLER;
    case R5SpirvDescriptorKind::SampledImage: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    case R5SpirvDescriptorKind::StorageImage: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    case R5SpirvDescriptorKind::CombinedImageSampler:
        return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    case R5SpirvDescriptorKind::UniformBuffer: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    case R5SpirvDescriptorKind::StorageBuffer: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    }
    return VK_DESCRIPTOR_TYPE_MAX_ENUM;
}

VkShaderStageFlags shader_stages(R5ShaderStageMask stages) noexcept
{
    VkShaderStageFlags result = 0;
    if (stages & r5_shader_stage_bit(R5ShaderStage::Vertex))
        result |= VK_SHADER_STAGE_VERTEX_BIT;
    if (stages & r5_shader_stage_bit(R5ShaderStage::TessellationControl))
        result |= VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
    if (stages & r5_shader_stage_bit(R5ShaderStage::TessellationEvaluation))
        result |= VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
    if (stages & r5_shader_stage_bit(R5ShaderStage::Geometry))
        result |= VK_SHADER_STAGE_GEOMETRY_BIT;
    if (stages & r5_shader_stage_bit(R5ShaderStage::Fragment))
        result |= VK_SHADER_STAGE_FRAGMENT_BIT;
    if (stages & r5_shader_stage_bit(R5ShaderStage::Compute))
        result |= VK_SHADER_STAGE_COMPUTE_BIT;
    return result;
}

constexpr R5ShaderStageMask AllShaderStages =
    r5_shader_stage_bit(R5ShaderStage::Vertex) |
    r5_shader_stage_bit(R5ShaderStage::TessellationControl) |
    r5_shader_stage_bit(R5ShaderStage::TessellationEvaluation) |
    r5_shader_stage_bit(R5ShaderStage::Geometry) |
    r5_shader_stage_bit(R5ShaderStage::Fragment) |
    r5_shader_stage_bit(R5ShaderStage::Compute);

std::uint32_t requested_capacity(R5SpirvDescriptorKind kind,
    const R5RenderGraphBindlessCapacities& capacities) noexcept
{
    switch (kind)
    {
    case R5SpirvDescriptorKind::Sampler: return capacities.samplers;
    case R5SpirvDescriptorKind::SampledImage: return capacities.sampled_images;
    case R5SpirvDescriptorKind::StorageImage: return capacities.storage_images;
    case R5SpirvDescriptorKind::CombinedImageSampler:
        return std::min(capacities.samplers, capacities.sampled_images);
    case R5SpirvDescriptorKind::UniformBuffer: return capacities.uniform_buffers;
    case R5SpirvDescriptorKind::StorageBuffer: return capacities.storage_buffers;
    }
    return 0;
}

std::uint32_t capacity_share(R5SpirvDescriptorKind kind,
    const R5RenderGraphVulkanDescriptorLimits& limits,
    const std::array<std::uint32_t, DescriptorKindCount>& counts) noexcept
{
    const auto count = [&](R5SpirvDescriptorKind value) {
        return counts[kind_index(value)];
    };
    std::uint32_t kind_share = 0;
    switch (kind)
    {
    case R5SpirvDescriptorKind::Sampler:
        kind_share = limits.samplers /
            (count(kind) + count(R5SpirvDescriptorKind::CombinedImageSampler));
        break;
    case R5SpirvDescriptorKind::SampledImage:
        kind_share = limits.sampled_images /
            (count(kind) + count(R5SpirvDescriptorKind::CombinedImageSampler));
        break;
    case R5SpirvDescriptorKind::StorageImage:
        kind_share = limits.storage_images / count(kind);
        break;
    case R5SpirvDescriptorKind::CombinedImageSampler:
        kind_share = std::min(
            limits.samplers /
                (count(kind) + count(R5SpirvDescriptorKind::Sampler)),
            limits.sampled_images /
                (count(kind) + count(R5SpirvDescriptorKind::SampledImage)));
        break;
    case R5SpirvDescriptorKind::UniformBuffer:
        kind_share = limits.uniform_buffers / count(kind);
        break;
    case R5SpirvDescriptorKind::StorageBuffer:
        kind_share = limits.storage_buffers / count(kind);
        break;
    }
    std::uint32_t runtime_bindings = 0;
    for (std::uint32_t value : counts)
        runtime_bindings += value;
    return std::min({kind_share, limits.per_stage_resources / runtime_bindings,
        limits.update_after_bind_descriptors / runtime_bindings});
}

VkDescriptorBindingFlags binding_flags(std::uint32_t flags) noexcept
{
    VkDescriptorBindingFlags result = 0;
    if (flags & R5RenderGraphDescriptorPartiallyBound)
        result |= VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    if (flags & R5RenderGraphDescriptorUpdateAfterBind)
        result |= VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
    if (flags & R5RenderGraphDescriptorUpdateUnusedWhilePending)
        result |= VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    return result;
}

bool overlaps(const R5RenderGraphPushConstantLayout& left,
    const R5RenderGraphPushConstantLayout& right) noexcept
{
    return left.offset < right.offset + right.size && right.offset < left.offset + left.size;
}

bool same_pipeline_contract(const R5RenderGraphGraphicsNodePlan& left,
    const R5RenderGraphGraphicsNodePlan& right) noexcept
{
    if (left.node_id != right.node_id || left.operation != right.operation ||
        left.color_attachments != right.color_attachments ||
        left.topology != right.topology || left.cull_mode != right.cull_mode ||
        left.front_face != right.front_face ||
        left.depth_test_enable != right.depth_test_enable ||
        left.depth_write_enable != right.depth_write_enable ||
        left.depth_compare_operation != right.depth_compare_operation ||
        left.blend_enable != right.blend_enable ||
        left.blend_mode != right.blend_mode || left.samples != right.samples ||
        left.stages.size() != right.stages.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < left.stages.size(); ++index)
    {
        const auto& old_stage = left.stages[index];
        const auto& new_stage = right.stages[index];
        if (old_stage.stage != new_stage.stage ||
            old_stage.source_identity != new_stage.source_identity ||
            old_stage.entry_point != new_stage.entry_point)
        {
            return false;
        }
    }
    return true;
}
} // namespace

R5RenderGraphVulkanDescriptorLimits r5_render_graph_vulkan_descriptor_limits(
    const VkPhysicalDeviceProperties& properties,
    const VkPhysicalDeviceDescriptorIndexingProperties& descriptor_indexing) noexcept
{
    return {
        std::min(descriptor_indexing.maxDescriptorSetUpdateAfterBindSamplers,
            descriptor_indexing.maxPerStageDescriptorUpdateAfterBindSamplers),
        std::min(descriptor_indexing.maxDescriptorSetUpdateAfterBindSampledImages,
            descriptor_indexing.maxPerStageDescriptorUpdateAfterBindSampledImages),
        std::min(descriptor_indexing.maxDescriptorSetUpdateAfterBindStorageImages,
            descriptor_indexing.maxPerStageDescriptorUpdateAfterBindStorageImages),
        std::min(descriptor_indexing.maxDescriptorSetUpdateAfterBindUniformBuffers,
            descriptor_indexing.maxPerStageDescriptorUpdateAfterBindUniformBuffers),
        std::min(descriptor_indexing.maxDescriptorSetUpdateAfterBindStorageBuffers,
            descriptor_indexing.maxPerStageDescriptorUpdateAfterBindStorageBuffers),
        descriptor_indexing.maxPerStageUpdateAfterBindResources,
        descriptor_indexing.maxUpdateAfterBindDescriptorsInAllPools,
        properties.limits.maxPushConstantsSize,
    };
}

R5RenderGraphVulkanLayoutOwner::R5RenderGraphVulkanLayoutOwner(VkDevice device,
    R5RenderGraphVulkanLayoutApi api, R5RenderGraphVulkanDescriptorLimits limits,
    R5RenderGraphBindlessCapacities capacities, std::uint32_t frames_in_flight)
    : device_(device), api_(api), limits_(limits), capacities_(capacities),
      frames_in_flight_(frames_in_flight), frame_submission_serials_(frames_in_flight)
{
}

R5RenderGraphVulkanLayoutOwner::~R5RenderGraphVulkanLayoutOwner()
{
    destroy(pending_pipeline_reload_);
    destroy(pending_);
    destroy(active_);
    destroy(kept_);
    for (auto& generation : retired_)
        destroy(generation.generation);
    for (auto& retired : retired_pipelines_)
    {
        for (VkPipeline pipeline : retired.pipelines)
            api_.destroy_pipeline(device_, pipeline, nullptr);
    }
    for (auto& image : persistent_images_)
    {
        if (image.views[0] != VK_NULL_HANDLE)
            api_.destroy_image_view(device_, image.views[0], nullptr);
        api_.destroy_image_resource(
            api_.memory_context, &image.images[0], &image.memory);
    }
    for (auto& buffer : persistent_buffers_)
    {
        api_.destroy_buffer_resource(api_.memory_context,
            &buffer.buffers[0], &buffer.memories[0]);
    }
}

bool R5RenderGraphVulkanLayoutOwner::stage(
    const R5RenderGraphLayoutPlan& plan, std::string& diagnostics)
{
    return stage(plan, {}, {}, {}, {}, VK_FORMAT_UNDEFINED, diagnostics);
}

bool R5RenderGraphVulkanLayoutOwner::stage(
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphResourcePlan& resources, VkExtent2D extent,
    std::string& diagnostics)
{
    return stage(layout, resources, {}, {}, extent, VK_FORMAT_UNDEFINED,
        diagnostics);
}

bool R5RenderGraphVulkanLayoutOwner::stage(
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphResourcePlan& resources,
    const R5RenderGraphSynchronizationPlan& synchronization,
    VkExtent2D extent, std::string& diagnostics)
{
    return stage(layout, resources, synchronization, {}, extent,
        VK_FORMAT_UNDEFINED, diagnostics);
}

bool R5RenderGraphVulkanLayoutOwner::stage(
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphResourcePlan& resources,
    const R5RenderGraphSynchronizationPlan& synchronization,
    const R5RenderGraphRenderingPlan& rendering, VkExtent2D extent,
    VkFormat external_present_format, std::string& diagnostics)
{
    R5RenderGraphVulkanLayoutGeneration candidate;
    candidate.generation = next_generation_;
    candidate.extent = extent;
    candidate.external_present_format = external_present_format;
    if (!materialize(layout, resources, synchronization, rendering, extent,
            external_present_format, candidate, diagnostics))
    {
        destroy(candidate);
        return false;
    }
    candidate.generation = 0;
    destroy(pending_pipeline_reload_);
    destroy(pending_);
    pending_ = std::move(candidate);
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::stage_pipeline_reload(
    const R5RenderGraphRenderingPlan& rendering, std::string& diagnostics)
{
    diagnostics.clear();
    if (active_.descriptor_pool == VK_NULL_HANDLE)
    {
        diagnostics = "No active render graph can reload shader pipelines";
        return false;
    }
    if (pending_.descriptor_pool != VK_NULL_HANDLE)
    {
        diagnostics = "A complete render-graph candidate is already staged";
        return false;
    }
    if (rendering.nodes.size() != active_.rendering_plan.nodes.size() ||
        rendering.compute_nodes.size() !=
            active_.rendering_plan.compute_nodes.size())
    {
        diagnostics = "Shader reload changed the render-graph pipeline set";
        return false;
    }

    R5RenderGraphVulkanLayoutGeneration candidate;
    candidate.generation = active_.generation;
    candidate.vulkan_rendering_plan = active_.vulkan_rendering_plan;
    candidate.nodes.reserve(active_.nodes.size());
    for (const auto& handles : active_.nodes)
    {
        candidate.nodes.push_back({
            .node_id = handles.node_id,
            .pipeline = handles.pipeline,
        });
    }
    for (const auto& node : rendering.nodes)
    {
        const auto old_node = std::ranges::find(
            active_.rendering_plan.nodes, node.node_id,
            &R5RenderGraphGraphicsNodePlan::node_id);
        const auto vulkan_node = std::ranges::find(
            candidate.vulkan_rendering_plan.nodes, node.node_id,
            &R5RenderGraphVulkanGraphicsNodePlan::node_id);
        if (old_node == active_.rendering_plan.nodes.end() ||
            vulkan_node == candidate.vulkan_rendering_plan.nodes.end() ||
            !same_pipeline_contract(*old_node, node))
        {
            diagnostics = "Shader reload changed the pipeline contract for node '" +
                node.node_id + "'";
            return false;
        }
        vulkan_node->stages = node.stages;
    }
    for (const auto& node : rendering.compute_nodes)
    {
        const auto old_node = std::ranges::find(
            active_.rendering_plan.compute_nodes, node.node_id,
            &R5RenderGraphComputeNodePlan::node_id);
        const auto vulkan_node = std::ranges::find(
            candidate.vulkan_rendering_plan.compute_nodes, node.node_id,
            &R5RenderGraphVulkanComputeNodePlan::node_id);
        if (old_node == active_.rendering_plan.compute_nodes.end() ||
            vulkan_node ==
                candidate.vulkan_rendering_plan.compute_nodes.end())
        {
            diagnostics = "Shader reload changed the compute pipeline set";
            return false;
        }
        vulkan_node->stage = node.stage;
    }
    if (!materialize_graphics_pipelines(candidate, diagnostics) ||
        !materialize_compute_pipelines(candidate, diagnostics))
    {
        for (auto& node : candidate.nodes)
        {
            if (node.graphics_pipeline != VK_NULL_HANDLE)
                api_.destroy_pipeline(device_, node.graphics_pipeline, nullptr);
            if (node.compute_pipeline != VK_NULL_HANDLE)
                api_.destroy_pipeline(device_, node.compute_pipeline, nullptr);
        }
        return false;
    }

    PipelineReload reload;
    reload.rendering_plan = rendering;
    reload.vulkan_rendering_plan = std::move(candidate.vulkan_rendering_plan);
    reload.nodes = std::move(candidate.nodes);
    destroy(pending_pipeline_reload_);
    pending_pipeline_reload_ = std::move(reload);
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::publish_at_frame_boundary(bool keep_active)
{
    if (pending_.shared_sets[0] == VK_NULL_HANDLE ||
        next_generation_ == std::numeric_limits<std::uint64_t>::max())
        return false;
    // The active one is retired below unless it is kept.
    retired_.reserve(retired_.size() + 2);
    forget_kept();
    pending_.generation = next_generation_++;
    if (active_.shared_sets[0] != VK_NULL_HANDLE)
    {
        if (keep_active)
            kept_ = std::move(active_);
        else
            retired_.push_back({last_submission_serial_, std::move(active_)});
    }
    active_ = std::move(pending_);
    pending_ = {};
    collect_completed();
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::switch_to_kept(
    VkExtent2D extent, VkFormat external_present_format)
{
    if (kept_.shared_sets[0] == VK_NULL_HANDLE || kept_.extent.width != extent.width ||
        kept_.extent.height != extent.height ||
        kept_.external_present_format != external_present_format)
    {
        return false;
    }
    destroy(pending_pipeline_reload_);
    std::swap(active_, kept_);
    return true;
}

void R5RenderGraphVulkanLayoutOwner::forget_kept()
{
    if (kept_.shared_sets[0] == VK_NULL_HANDLE)
        return;
    retired_.push_back({last_submission_serial_, std::move(kept_)});
    kept_ = {};
}

bool R5RenderGraphVulkanLayoutOwner::publish_pipeline_reload_at_frame_boundary()
{
    if (pending_pipeline_reload_.nodes.empty() ||
        active_.descriptor_pool == VK_NULL_HANDLE)
    {
        return false;
    }
    forget_kept();

    RetiredPipelines retired;
    retired.retire_after = last_submission_serial_;
    retired.pipelines.reserve(pending_pipeline_reload_.nodes.size());
    for (auto& replacement : pending_pipeline_reload_.nodes)
    {
        const auto active_node = std::ranges::find(
            active_.nodes, replacement.node_id,
            &R5RenderGraphVulkanNodeLayouts::node_id);
        if (active_node == active_.nodes.end())
            return false;
        if (replacement.graphics_pipeline != VK_NULL_HANDLE)
        {
            std::swap(active_node->graphics_pipeline,
                replacement.graphics_pipeline);
            retired.pipelines.push_back(replacement.graphics_pipeline);
            replacement.graphics_pipeline = VK_NULL_HANDLE;
        }
        if (replacement.compute_pipeline != VK_NULL_HANDLE)
        {
            std::swap(active_node->compute_pipeline,
                replacement.compute_pipeline);
            retired.pipelines.push_back(replacement.compute_pipeline);
            replacement.compute_pipeline = VK_NULL_HANDLE;
        }
    }
    active_.rendering_plan = std::move(
        pending_pipeline_reload_.rendering_plan);
    active_.vulkan_rendering_plan = std::move(
        pending_pipeline_reload_.vulkan_rendering_plan);
    ++active_.pipeline_reloads;
    pending_pipeline_reload_ = {};
    if (!retired.pipelines.empty())
        retired_pipelines_.push_back(std::move(retired));
    collect_completed();
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::notify_frame_submitted(
    std::uint32_t frame_index, std::string& diagnostics)
{
    diagnostics.clear();
    if (frame_index >= frame_submission_serials_.size() ||
        active_.descriptor_pool == VK_NULL_HANDLE)
    {
        diagnostics = "Frame submission has an invalid frame index or no active graph";
        return false;
    }
    if (frame_submission_serials_[frame_index] != 0)
    {
        diagnostics = "Frame slot was submitted again before its fence completed";
        return false;
    }
    if (last_submission_serial_ == std::numeric_limits<std::uint64_t>::max())
    {
        diagnostics = "Render-graph submission serial overflowed";
        return false;
    }
    frame_submission_serials_[frame_index] = ++last_submission_serial_;
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::notify_frame_fence_completed(
    std::uint32_t frame_index, std::string& diagnostics)
{
    diagnostics.clear();
    if (frame_index >= frame_submission_serials_.size())
    {
        diagnostics = "Frame-fence completion has an invalid frame index";
        return false;
    }
    completed_submission_serial_ =
        std::max(completed_submission_serial_, frame_submission_serials_[frame_index]);
    frame_submission_serials_[frame_index] = 0;
    collect_completed();
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::allocate_material_slot(std::uint32_t binding,
    R5SpirvDescriptorKind kind, R5RenderGraphBindlessSlot& slot,
    std::string& diagnostics)
{
    diagnostics.clear();
    slot = {};
    if (active_.descriptor_pool == VK_NULL_HANDLE)
    {
        diagnostics = "No active render-graph generation can allocate a material slot";
        return false;
    }
    const auto table = std::ranges::find_if(active_.bindless_tables,
        [&](const auto& candidate) {
            return candidate.binding == binding && candidate.kind == kind;
        });
    if (table == active_.bindless_tables.end())
    {
        diagnostics = "Material slot binding is not a runtime array in shared set 1";
        return false;
    }
    const auto available = std::ranges::find(table->states, std::uint8_t{0});
    if (available == table->states.end())
    {
        diagnostics = "Bindless material descriptor array is full";
        return false;
    }
    const std::uint32_t index = static_cast<std::uint32_t>(
        std::distance(table->states.begin(), available));
    *available = 1;
    table->retire_after[index] = 0;
    slot = {active_.generation, binding, index, kind};
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::release_material_slot(
    const R5RenderGraphBindlessSlot& slot, std::string& diagnostics)
{
    diagnostics.clear();
    if (!slot || (slot.generation != active_.generation && slot.generation != kept_.generation))
    {
        diagnostics = "Bindless material slot belongs to a stale graph generation";
        return false;
    }
    R5RenderGraphVulkanLayoutGeneration& generation =
        slot.generation == active_.generation ? active_ : kept_;
    const auto table = std::ranges::find_if(generation.bindless_tables,
        [&](const auto& candidate) {
            return candidate.binding == slot.binding && candidate.kind == slot.kind;
        });
    if (table == generation.bindless_tables.end() || slot.array_element >= table->states.size() ||
        table->states[slot.array_element] != 1)
    {
        diagnostics = "Bindless material slot is invalid or was already released";
        return false;
    }
    table->states[slot.array_element] = 2;
    ++table->retiring;
    table->retire_after[slot.array_element] = last_submission_serial_;
    collect_completed();
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::release_material_slot_if_current(
    const R5RenderGraphBindlessSlot& slot, std::string& diagnostics)
{
    diagnostics.clear();
    if (!slot || (slot.generation != active_.generation && slot.generation != kept_.generation))
        return true;
    return release_material_slot(slot, diagnostics);
}

bool R5RenderGraphVulkanLayoutOwner::write_pending(
    std::span<const R5RenderGraphVulkanDescriptorWrite> writes, std::string& diagnostics)
{
    if (pending_.descriptor_pool == VK_NULL_HANDLE)
    {
        diagnostics = "No staged render-graph descriptor generation exists";
        return false;
    }
    return write(pending_, writes, false, diagnostics);
}

bool R5RenderGraphVulkanLayoutOwner::write_active_unused(
    std::span<const R5RenderGraphVulkanDescriptorWrite> writes, std::string& diagnostics)
{
    if (active_.descriptor_pool == VK_NULL_HANDLE)
    {
        diagnostics = "No active render-graph descriptor generation exists";
        return false;
    }
    return write(active_, writes, true, diagnostics);
}

bool R5RenderGraphVulkanLayoutOwner::write_active_frame(
    std::uint32_t frame_index,
    std::span<const R5RenderGraphVulkanDescriptorWrite> writes,
    std::string& diagnostics)
{
    if (active_.descriptor_pool == VK_NULL_HANDLE ||
        frame_index >= frame_submission_serials_.size())
    {
        diagnostics = "No active render-graph frame descriptor slot exists";
        return false;
    }
    if (frame_submission_serials_[frame_index] != 0)
    {
        diagnostics = "Render-graph frame descriptors are still in flight";
        return false;
    }
    if (std::ranges::any_of(writes, [frame_index](const auto& write) {
            return write.descriptor_set == 1 ||
                write.frame_index != frame_index;
        }))
    {
        diagnostics = "Frame-local descriptor write targets a shared set or another frame slot";
        return false;
    }
    return write(active_, writes, false, diagnostics);
}

const R5RenderGraphVulkanLayoutGeneration* R5RenderGraphVulkanLayoutOwner::active() const noexcept
{
    return active_.shared_sets[0] == VK_NULL_HANDLE ? nullptr : &active_;
}

const R5RenderGraphVulkanLayoutGeneration* R5RenderGraphVulkanLayoutOwner::pending() const noexcept
{
    return pending_.shared_sets[0] == VK_NULL_HANDLE ? nullptr : &pending_;
}

std::uint64_t R5RenderGraphVulkanLayoutOwner::last_submission_serial() const noexcept
{
    return last_submission_serial_;
}

std::uint64_t R5RenderGraphVulkanLayoutOwner::completed_submission_serial() const noexcept
{
    return completed_submission_serial_;
}

bool R5RenderGraphVulkanLayoutOwner::materialize(
    const R5RenderGraphLayoutPlan& plan,
    const R5RenderGraphResourcePlan& resources,
    const R5RenderGraphSynchronizationPlan& synchronization,
    const R5RenderGraphRenderingPlan& rendering, VkExtent2D extent,
    VkFormat external_present_format,
    R5RenderGraphVulkanLayoutGeneration& generation, std::string& diagnostics)
{
    diagnostics.clear();
    if (device_ == VK_NULL_HANDLE || !api_.create_descriptor_set_layout ||
        !api_.destroy_descriptor_set_layout || !api_.create_pipeline_layout ||
        !api_.destroy_pipeline_layout || !api_.create_descriptor_pool ||
        !api_.destroy_descriptor_pool || !api_.allocate_descriptor_sets ||
        !api_.update_descriptor_sets || frames_in_flight_ == 0)
    {
        diagnostics = "Vulkan layout owner is missing its device or call table";
        return false;
    }
    if (plan.shared_sets.size() != 2 || plan.shared_sets[0].descriptor_set != 0 ||
        plan.shared_sets[1].descriptor_set != 1)
    {
        diagnostics = "Render-graph layout plan must contain shared descriptor sets 0 and 1";
        return false;
    }

    generation.resolved_plan = plan;
    generation.resource_plan = resources;
    generation.synchronization_plan = synchronization;
    generation.rendering_plan = rendering;
    if ((!rendering.nodes.empty() || !rendering.compute_nodes.empty()) &&
        !resolve_r5_render_graph_vulkan_rendering_plan(rendering, extent,
            external_present_format, generation.vulkan_rendering_plan,
            diagnostics))
    {
        return false;
    }
    std::array<std::uint32_t, DescriptorKindCount> runtime_counts = {};
    for (const auto& set : generation.resolved_plan.shared_sets)
    {
        for (const auto& binding : set.bindings)
        {
            if (binding.descriptor_count == 0)
                ++runtime_counts[kind_index(binding.kind)];
        }
    }
    for (const auto& node : generation.resolved_plan.nodes)
    {
        if (std::ranges::any_of(node.local_set.bindings,
                [](const auto& binding) { return binding.descriptor_count == 0; }))
        {
            diagnostics = "Runtime descriptor arrays must use shared set 0 or 1";
            return false;
        }
    }
    for (auto& set : generation.resolved_plan.shared_sets)
    {
        for (auto& binding : set.bindings)
        {
            if (binding.descriptor_count != 0)
                continue;
            const std::uint32_t resolved = std::min(
                requested_capacity(binding.kind, capacities_),
                capacity_share(binding.kind, limits_, runtime_counts));
            if (resolved == 0)
            {
                diagnostics = "Selected device has no capacity for a bindless descriptor binding";
                return false;
            }
            binding.descriptor_count = resolved;
        }
    }
    for (const auto& binding : generation.resolved_plan.shared_sets[1].bindings)
    {
        if ((binding.flags & R5RenderGraphDescriptorPartiallyBound) == 0)
            continue;
        R5RenderGraphVulkanBindlessTable table;
        table.binding = binding.binding;
        table.kind = binding.kind;
        table.states.resize(binding.descriptor_count);
        table.retire_after.resize(binding.descriptor_count);
        generation.bindless_tables.push_back(std::move(table));
    }

    const std::string debug_prefix = graph_debug_prefix(generation.generation);

    const auto create_set = [&](const R5RenderGraphDescriptorSetLayout& set,
                                VkDescriptorSetLayout& handle,
                                const std::string& debug_name) {
        std::vector<VkDescriptorSetLayoutBinding> bindings;
        std::vector<VkDescriptorBindingFlags> flags;
        bindings.reserve(set.bindings.size());
        flags.reserve(set.bindings.size());
        bool requires_update_after_bind = false;
        for (const auto& binding : set.bindings)
        {
            const VkShaderStageFlags stages = shader_stages(binding.stages);
            if (binding.descriptor_count == 0 || stages == 0 ||
                (binding.stages & ~AllShaderStages) != 0)
            {
                diagnostics = "Descriptor binding has an invalid count or shader-stage mask";
                return false;
            }
            bindings.push_back({binding.binding, descriptor_type(binding.kind),
                binding.descriptor_count, stages, nullptr});
            flags.push_back(binding_flags(binding.flags));
            requires_update_after_bind = requires_update_after_bind ||
                (binding.flags & R5RenderGraphDescriptorUpdateAfterBind) != 0;
        }
        if (requires_update_after_bind != set.update_after_bind)
        {
            diagnostics = "Descriptor set update-after-bind policy disagrees with its bindings";
            return false;
        }
        VkDescriptorSetLayoutBindingFlagsCreateInfo binding_flags_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
            .bindingCount = static_cast<std::uint32_t>(flags.size()),
            .pBindingFlags = flags.data(),
        };
        VkDescriptorSetLayoutCreateInfo create_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .pNext = flags.empty() ? nullptr : &binding_flags_info,
            .flags = set.update_after_bind ?
                VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT : 0U,
            .bindingCount = static_cast<std::uint32_t>(bindings.size()),
            .pBindings = bindings.data(),
        };
        const VkResult result = api_.create_descriptor_set_layout(
            device_, &create_info, nullptr, &handle);
        if (result != VK_SUCCESS)
        {
            diagnostics = "vkCreateDescriptorSetLayout failed with VkResult " +
                std::to_string(static_cast<int>(result));
            return false;
        }
        set_debug_name(api_, device_, VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT,
            handle, debug_name);
        return true;
    };

    for (std::size_t index = 0; index < generation.shared_sets.size(); ++index)
    {
        const std::string name = debug_prefix +
            (index == 0 ? ".descriptor_set_layout.frame" :
                          ".descriptor_set_layout.material");
        if (!create_set(generation.resolved_plan.shared_sets[index],
                generation.shared_sets[index], name))
            return false;
    }
    generation.nodes.reserve(generation.resolved_plan.nodes.size());
    for (const auto& node : generation.resolved_plan.nodes)
    {
        if (node.local_set.descriptor_set != 2)
        {
            diagnostics = "Render-graph node local descriptor set must be set 2";
            return false;
        }
        R5RenderGraphVulkanNodeLayouts handles;
        handles.node_id = node.node_id;
        const std::string node_prefix =
            debug_prefix + ".node." + node.node_id;
        if (!create_set(node.local_set, handles.local_set,
                node_prefix + ".descriptor_set_layout.local"))
            return false;

        std::vector<VkPushConstantRange> push_constants;
        push_constants.reserve(node.push_constants.size());
        for (std::size_t index = 0; index < node.push_constants.size(); ++index)
        {
            const auto& range = node.push_constants[index];
            const VkShaderStageFlags stages = shader_stages(range.stages);
            if (range.size == 0 || stages == 0 ||
                (range.stages & ~AllShaderStages) != 0 ||
                range.offset > limits_.max_push_constants_size ||
                range.size > limits_.max_push_constants_size - range.offset)
            {
                diagnostics = "Push-constant range exceeds the selected device limit";
                api_.destroy_descriptor_set_layout(device_, handles.local_set, nullptr);
                return false;
            }
            for (std::size_t prior = 0; prior < index; ++prior)
            {
                if (overlaps(range, node.push_constants[prior]) &&
                    (range.stages & node.push_constants[prior].stages) != 0)
                {
                    diagnostics = "Overlapping push-constant ranges reuse a shader stage";
                    api_.destroy_descriptor_set_layout(device_, handles.local_set, nullptr);
                    return false;
                }
            }
            push_constants.push_back({stages, range.offset, range.size});
        }
        const std::array<VkDescriptorSetLayout, 3> sets = {
            generation.shared_sets[0], generation.shared_sets[1], handles.local_set};
        VkPipelineLayoutCreateInfo create_info = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount = static_cast<std::uint32_t>(sets.size()),
            .pSetLayouts = sets.data(),
            .pushConstantRangeCount = static_cast<std::uint32_t>(push_constants.size()),
            .pPushConstantRanges = push_constants.data(),
        };
        const VkResult result = api_.create_pipeline_layout(
            device_, &create_info, nullptr, &handles.pipeline);
        if (result != VK_SUCCESS)
        {
            api_.destroy_descriptor_set_layout(device_, handles.local_set, nullptr);
            diagnostics = "vkCreatePipelineLayout failed with VkResult " +
                std::to_string(static_cast<int>(result));
            return false;
        }
        set_debug_name(api_, device_, VK_OBJECT_TYPE_PIPELINE_LAYOUT,
            handles.pipeline, node_prefix + ".pipeline_layout");
        generation.nodes.push_back(std::move(handles));
    }

    std::vector<VkDescriptorPoolSize> pool_sizes;
    const auto add_pool_descriptors = [&](const R5RenderGraphDescriptorSetLayout& set,
                                          std::uint32_t copies) {
        for (const auto& binding : set.bindings)
        {
            const std::uint64_t added =
                static_cast<std::uint64_t>(binding.descriptor_count) * copies;
            const auto found = std::ranges::find_if(pool_sizes, [&](const auto& size) {
                return size.type == descriptor_type(binding.kind);
            });
            const std::uint64_t existing =
                found == pool_sizes.end() ? 0 : found->descriptorCount;
            if (added > std::numeric_limits<std::uint32_t>::max() - existing)
            {
                diagnostics = "Render-graph descriptor pool size exceeds Vulkan's 32-bit limit";
                return false;
            }
            if (found == pool_sizes.end())
            {
                pool_sizes.push_back(
                    {descriptor_type(binding.kind), static_cast<std::uint32_t>(added)});
            }
            else
            {
                found->descriptorCount += static_cast<std::uint32_t>(added);
            }
        }
        return true;
    };
    if (!add_pool_descriptors(generation.resolved_plan.shared_sets[0], frames_in_flight_) ||
        !add_pool_descriptors(generation.resolved_plan.shared_sets[1], 1))
    {
        return false;
    }
    for (const auto& node : generation.resolved_plan.nodes)
    {
        if (!add_pool_descriptors(node.local_set, frames_in_flight_))
            return false;
    }
    if (pool_sizes.empty())
        pool_sizes.push_back({VK_DESCRIPTOR_TYPE_SAMPLER, 1});

    const std::uint64_t max_sets_64 = static_cast<std::uint64_t>(frames_in_flight_) + 1U +
        static_cast<std::uint64_t>(generation.nodes.size()) * frames_in_flight_;
    if (max_sets_64 > std::numeric_limits<std::uint32_t>::max())
    {
        diagnostics = "Render-graph descriptor-set count exceeds Vulkan's 32-bit limit";
        return false;
    }
    const bool update_after_bind = generation.resolved_plan.shared_sets[0].update_after_bind ||
        generation.resolved_plan.shared_sets[1].update_after_bind ||
        std::ranges::any_of(generation.resolved_plan.nodes,
            [](const auto& node) { return node.local_set.update_after_bind; });
    std::uint64_t pool_descriptor_count = 0;
    for (const auto& size : pool_sizes)
        pool_descriptor_count += size.descriptorCount;
    if (update_after_bind &&
        pool_descriptor_count > limits_.update_after_bind_descriptors)
    {
        diagnostics = "Render-graph descriptor pool exceeds the device-wide update-after-bind limit";
        return false;
    }
    VkDescriptorPoolCreateInfo pool_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags = update_after_bind ? VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT : 0U,
        .maxSets = static_cast<std::uint32_t>(max_sets_64),
        .poolSizeCount = static_cast<std::uint32_t>(pool_sizes.size()),
        .pPoolSizes = pool_sizes.data(),
    };
    VkResult result = api_.create_descriptor_pool(
        device_, &pool_info, nullptr, &generation.descriptor_pool);
    if (result != VK_SUCCESS)
    {
        diagnostics = "vkCreateDescriptorPool failed with VkResult " +
            std::to_string(static_cast<int>(result));
        return false;
    }
    set_debug_name(api_, device_, VK_OBJECT_TYPE_DESCRIPTOR_POOL,
        generation.descriptor_pool, debug_prefix + ".descriptor_pool");

    std::vector<VkDescriptorSetLayout> allocation_layouts;
    allocation_layouts.reserve(static_cast<std::size_t>(max_sets_64));
    for (std::uint32_t frame = 0; frame < frames_in_flight_; ++frame)
        allocation_layouts.push_back(generation.shared_sets[0]);
    allocation_layouts.push_back(generation.shared_sets[1]);
    for (const auto& node : generation.nodes)
    {
        for (std::uint32_t frame = 0; frame < frames_in_flight_; ++frame)
            allocation_layouts.push_back(node.local_set);
    }
    std::vector<VkDescriptorSet> allocated(allocation_layouts.size());
    VkDescriptorSetAllocateInfo allocate_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = generation.descriptor_pool,
        .descriptorSetCount = static_cast<std::uint32_t>(allocation_layouts.size()),
        .pSetLayouts = allocation_layouts.data(),
    };
    result = api_.allocate_descriptor_sets(device_, &allocate_info, allocated.data());
    if (result != VK_SUCCESS)
    {
        diagnostics = "vkAllocateDescriptorSets failed with VkResult " +
            std::to_string(static_cast<int>(result));
        return false;
    }
    auto allocated_set = allocated.begin();
    generation.frame_descriptors.assign(
        allocated_set, allocated_set + frames_in_flight_);
    allocated_set += frames_in_flight_;
    generation.material_descriptors = *allocated_set++;
    for (std::uint32_t frame = 0; frame < frames_in_flight_; ++frame)
    {
        set_debug_name(api_, device_, VK_OBJECT_TYPE_DESCRIPTOR_SET,
            generation.frame_descriptors[frame], debug_prefix +
                ".descriptor_set.frame[" + std::to_string(frame) + "]");
    }
    set_debug_name(api_, device_, VK_OBJECT_TYPE_DESCRIPTOR_SET,
        generation.material_descriptors,
        debug_prefix + ".descriptor_set.material");
    for (auto& node : generation.nodes)
    {
        node.frame_descriptors.assign(allocated_set, allocated_set + frames_in_flight_);
        allocated_set += frames_in_flight_;
        for (std::uint32_t frame = 0; frame < frames_in_flight_; ++frame)
        {
            set_debug_name(api_, device_, VK_OBJECT_TYPE_DESCRIPTOR_SET,
                node.frame_descriptors[frame], debug_prefix + ".node." +
                    node.node_id + ".descriptor_set.local[" +
                    std::to_string(frame) + "]");
        }
    }
    return materialize_images(generation, extent, diagnostics) &&
        materialize_buffers(generation, diagnostics) &&
        materialize_graphics_pipelines(generation, diagnostics) &&
        materialize_compute_pipelines(generation, diagnostics);
}

VkMemoryRequirements r5_place_render_graph_transients(
    std::span<R5RenderGraphTransientRange* const> ranges)
{
    VkMemoryRequirements total = {.size = 0, .alignment = 1, .memoryTypeBits = ~0U};
    std::vector<R5RenderGraphTransientRange*> order(ranges.begin(), ranges.end());
    // The largest first, and equal ones in the order of their first use, which
    // needs the fewest places. Each goes to the lowest offset it can have.
    std::ranges::stable_sort(order, [](const auto* left, const auto* right) {
        return left->requirements.size != right->requirements.size ?
            left->requirements.size > right->requirements.size :
            left->first_node < right->first_node;
    });
    for (std::size_t index = 0; index != order.size(); ++index)
    {
        R5RenderGraphTransientRange& range = *order[index];
        const VkDeviceSize alignment = range.requirements.alignment;
        range.offset = 0;
        for (bool moved = true; moved;)
        {
            moved = false;
            for (std::size_t placed = 0; placed != index; ++placed)
            {
                const R5RenderGraphTransientRange& other = *order[placed];
                const VkDeviceSize end = other.offset + other.requirements.size;
                const bool separate = range.offset >= end ||
                    other.offset >= range.offset + range.requirements.size;
                const bool shareable = (range.last_node < other.first_node ||
                        other.last_node < range.first_node) &&
                    range.image_class == other.image_class &&
                    (range.image_class == 0 || range.offset == other.offset);
                if (separate || shareable)
                    continue;
                range.offset = (end + alignment - 1) / alignment * alignment;
                moved = true;
            }
        }
        total.size = std::max(
            total.size, range.offset + range.requirements.size);
        total.alignment = std::max(total.alignment, alignment);
        total.memoryTypeBits &= range.requirements.memoryTypeBits;
    }
    return total;
}

template <typename Bind>
bool R5RenderGraphVulkanLayoutOwner::bind_transients(
    R5RenderGraphVulkanLayoutGeneration& generation,
    std::vector<R5RenderGraphTransientRange>& ranges, const char* label,
    const Bind& bind, std::string& diagnostics)
{
    // Resources that accept different memory types cannot share.
    std::vector<std::uint32_t> types;
    for (const R5RenderGraphTransientRange& range : ranges)
    {
        if (!std::ranges::contains(types, range.requirements.memoryTypeBits))
            types.push_back(range.requirements.memoryTypeBits);
    }
    for (const std::uint32_t type : types)
    {
        std::vector<R5RenderGraphTransientRange*> group;
        for (R5RenderGraphTransientRange& range : ranges)
        {
            if (range.requirements.memoryTypeBits == type)
                group.push_back(&range);
        }
        const VkMemoryRequirements requirements =
            r5_place_render_graph_transients(group);
        generation.transient_memories.emplace_back();
        VkResult result = api_.allocate_memory(api_.memory_context,
            &requirements, label, &generation.transient_memories.back());
        for (std::size_t index = 0; result == VK_SUCCESS && index != group.size(); ++index)
        {
            result = bind(static_cast<std::size_t>(group[index] - ranges.data()),
                generation.transient_memories.back(), group[index]->offset);
        }
        if (result != VK_SUCCESS)
        {
            diagnostics = std::string("Allocation of the ") + label +
                " failed with VkResult " + std::to_string(static_cast<int>(result));
            return false;
        }
    }
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::materialize_images(
    R5RenderGraphVulkanLayoutGeneration& generation, VkExtent2D extent,
    std::string& diagnostics)
{
    const bool owns_images = std::ranges::any_of(
        generation.resource_plan.images, [](const auto& image) {
            return image.lifetime != R5RenderGraphImageLifetime::External;
        });
    if (!owns_images)
        return true;
    const bool needs_frame_extent = std::ranges::any_of(
        generation.resource_plan.images, [](const auto& image) {
            return image.lifetime == R5RenderGraphImageLifetime::Transient &&
                (image.extent.width == 0 || image.extent.height == 0);
        });
    if ((needs_frame_extent && (extent.width == 0 || extent.height == 0)) ||
        !api_.create_image_resource || !api_.destroy_image_resource ||
        !api_.allocate_memory || !api_.free_memory || !api_.create_image ||
        !api_.get_image_memory_requirements || !api_.bind_image_memory ||
        !api_.create_image_view ||
        !api_.destroy_image_view)
    {
        diagnostics =
            "Graph image materialization is missing an extent or Vulkan call table";
        return false;
    }

    const auto create_view = [&](R5RenderGraphVulkanImageResource& image) {
        const std::string name = graph_debug_prefix(generation.generation) +
            ".image." + image.source;
        set_debug_name(api_, device_, VK_OBJECT_TYPE_IMAGE, image.images[0], name);
        const VkImageViewCreateInfo view_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = image.images[0],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = image.format,
            .components = {
                VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY},
            .subresourceRange = {
                image.format == VK_FORMAT_D32_SFLOAT ?
                    VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
                0, 1, 0, 1},
        };
        const VkResult result = api_.create_image_view(
            device_, &view_info, nullptr, &image.views[0]);
        if (result != VK_SUCCESS)
        {
            diagnostics = "vkCreateImageView failed for graph image '" +
                image.source + "' with VkResult " +
                std::to_string(static_cast<int>(result));
            return false;
        }
        set_debug_name(api_, device_, VK_OBJECT_TYPE_IMAGE_VIEW,
            image.views[0], name + ".view");
        image.images.resize(frames_in_flight_, image.images[0]);
        image.views.resize(frames_in_flight_, image.views[0]);
        return true;
    };
    std::vector<R5RenderGraphTransientRange> transients;
    std::vector<std::size_t> transient_images;
    for (const R5RenderGraphImageResourcePlan& planned :
        generation.resource_plan.images)
    {
        if (planned.lifetime == R5RenderGraphImageLifetime::External)
            continue;
        R5RenderGraphVulkanImageResource resource;
        resource.source = planned.source;
        resource.extent = planned.extent.width != 0 &&
                planned.extent.height != 0 ?
            VkExtent2D{planned.extent.width, planned.extent.height} : extent;
        resource.format = planned.format == R5RenderGraphImageFormat::Rgba8Unorm ?
            VK_FORMAT_R8G8B8A8_UNORM :
            planned.format == R5RenderGraphImageFormat::Rg8Unorm ?
            VK_FORMAT_R8G8_UNORM :
            planned.format == R5RenderGraphImageFormat::Rg16Float ?
            VK_FORMAT_R16G16_SFLOAT :
            planned.format == R5RenderGraphImageFormat::Rgba16Float ?
            VK_FORMAT_R16G16B16A16_SFLOAT :
            planned.format == R5RenderGraphImageFormat::D32Float ?
            VK_FORMAT_D32_SFLOAT : VK_FORMAT_UNDEFINED;
        if (planned.usage & R5RenderGraphImageColorAttachment)
            resource.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (planned.usage & R5RenderGraphImageSampled)
            resource.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        if (planned.usage & R5RenderGraphImageStorage)
            resource.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        if (planned.usage & R5RenderGraphImageDepthAttachment)
            resource.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (resource.format == VK_FORMAT_UNDEFINED || resource.usage == 0)
        {
            diagnostics = "Graph image '" + planned.source +
                "' has no Vulkan format or usage";
            return false;
        }
        // A frame capture copies some of them to the CPU.
        resource.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        resource.persistent =
            planned.lifetime == R5RenderGraphImageLifetime::Persistent;
        if (resource.persistent)
        {
            resource.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            const auto kept = std::ranges::find_if(persistent_images_,
                [&resource](const R5RenderGraphVulkanImageResource& existing) {
                    return existing.source == resource.source &&
                        existing.format == resource.format &&
                        existing.extent.width == resource.extent.width &&
                        existing.extent.height == resource.extent.height &&
                        existing.usage == resource.usage;
                });
            if (kept != persistent_images_.end())
            {
                generation.images.push_back(*kept);
                continue;
            }
        }
        resource.images.resize(1, VK_NULL_HANDLE);
        resource.views.resize(1, VK_NULL_HANDLE);
        std::vector<R5RenderGraphVulkanImageResource>& owner =
            resource.persistent ? persistent_images_ : generation.images;
        owner.push_back(std::move(resource));
        R5RenderGraphVulkanImageResource& created = owner.back();
        const VkImageCreateInfo image_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = created.format,
            .extent = {created.extent.width, created.extent.height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = created.usage,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        };
        const VkResult result = created.persistent ?
            api_.create_image_resource(api_.memory_context, &image_info,
                planned.source.c_str(), &created.images[0], &created.memory) :
            api_.create_image(device_, &image_info, nullptr, &created.images[0]);
        if (result != VK_SUCCESS)
        {
            diagnostics = "Graph image resource creation failed for '" +
                planned.source + "' with VkResult " +
                std::to_string(static_cast<int>(result));
        }
        if (!created.persistent)
        {
            if (result != VK_SUCCESS)
                return false;
            // The view needs an image with memory.
            transient_images.push_back(generation.images.size() - 1);
            const auto alike = std::ranges::find_if(transient_images,
                [&](std::size_t index) {
                    const R5RenderGraphVulkanImageResource& other = generation.images[index];
                    return other.format == created.format && other.usage == created.usage &&
                        other.extent.width == created.extent.width &&
                        other.extent.height == created.extent.height;
                });
            transients.push_back({
                .image_class = static_cast<std::uint32_t>(
                    alike - transient_images.begin() + 1),
                .first_node = planned.first_node, .last_node = planned.last_node});
            api_.get_image_memory_requirements(
                device_, created.images[0], &transients.back().requirements);
            continue;
        }
        // The generation rolls its own images back, but a retry must not find
        // an unfinished persistent one.
        if (result != VK_SUCCESS || !create_view(created))
        {
            if (created.images[0] != VK_NULL_HANDLE)
            {
                api_.destroy_image_resource(
                    api_.memory_context, &created.images[0], &created.memory);
            }
            persistent_images_.pop_back();
            return false;
        }
        uncleared_images_.push_back(created.images[0]);
        generation.images.push_back(created);
    }
    if (!bind_transients(generation, transients, "transient graph images",
            [&](std::size_t index, const R5VulkanAllocation& memory, VkDeviceSize offset) {
                return api_.bind_image_memory(api_.memory_context, &memory, offset,
                    generation.images[transient_images[index]].images[0]);
            }, diagnostics))
    {
        return false;
    }
    for (const std::size_t index : transient_images)
    {
        if (!create_view(generation.images[index]))
            return false;
    }

    std::vector<R5RenderGraphVulkanDescriptorWrite> writes;
    for (const R5RenderGraphImageDescriptorPlan& descriptor :
        generation.resource_plan.image_descriptors)
    {
        const auto resource = std::ranges::find(
            generation.images, descriptor.source,
            &R5RenderGraphVulkanImageResource::source);
        if (resource == generation.images.end())
        {
            const auto planned = std::ranges::find(
                generation.resource_plan.images, descriptor.source,
                &R5RenderGraphImageResourcePlan::source);
            if (planned != generation.resource_plan.images.end() &&
                planned->lifetime == R5RenderGraphImageLifetime::External)
            {
                continue;
            }
            diagnostics = "Graph image descriptor references missing image '" +
                descriptor.source + "'";
            return false;
        }
        for (std::uint32_t frame = 0; frame < frames_in_flight_; ++frame)
        {
            R5RenderGraphVulkanDescriptorWrite write;
            write.descriptor_set = descriptor.descriptor_set;
            write.frame_index = frame;
            write.node_id = descriptor.node_id;
            write.binding = descriptor.binding;
            write.kind = descriptor.kind;
            write.image.imageView = resource->views[frame];
            write.image.imageLayout =
                descriptor.kind == R5SpirvDescriptorKind::StorageImage ?
                VK_IMAGE_LAYOUT_GENERAL :
                r5_render_graph_sampled_layout(
                    resource->format == VK_FORMAT_D32_SFLOAT);
            writes.push_back(std::move(write));
        }
    }
    return write(generation, writes, false, diagnostics);
}

std::vector<VkBuffer> R5RenderGraphVulkanLayoutOwner::take_uncleared_buffers()
{
    return std::exchange(uncleared_buffers_, {});
}

std::vector<VkImage> R5RenderGraphVulkanLayoutOwner::take_uncleared_images()
{
    return std::exchange(uncleared_images_, {});
}

void R5RenderGraphVulkanLayoutOwner::clear_persistent()
{
    uncleared_buffers_.clear();
    for (const R5RenderGraphVulkanBufferResource& buffer : persistent_buffers_)
        uncleared_buffers_.push_back(buffer.buffers[0]);
    uncleared_images_.clear();
    for (const R5RenderGraphVulkanImageResource& image : persistent_images_)
        uncleared_images_.push_back(image.images[0]);
}

bool R5RenderGraphVulkanLayoutOwner::create_buffers(
    R5RenderGraphVulkanBufferResource& resource, std::uint32_t count,
    const std::string& debug_prefix, std::string& diagnostics)
{
    resource.buffers.resize(count, VK_NULL_HANDLE);
    resource.memories.resize(count);
    for (std::uint32_t frame = 0; frame < count; ++frame)
    {
        const VkBufferCreateInfo buffer_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = resource.size,
            .usage = resource.usage,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        };
        const VkResult result = api_.create_buffer_resource(api_.memory_context,
            &buffer_info, resource.source.c_str(), &resource.buffers[frame],
            &resource.memories[frame]);
        if (result != VK_SUCCESS)
        {
            diagnostics = "Graph buffer resource creation failed for '" +
                resource.source + "' with VkResult " +
                std::to_string(static_cast<int>(result));
            return false;
        }
        set_debug_name(api_, device_, VK_OBJECT_TYPE_BUFFER,
            resource.buffers[frame], debug_prefix + ".buffer." +
                resource.source + "[" + std::to_string(frame) + "]");
    }
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::materialize_buffers(
    R5RenderGraphVulkanLayoutGeneration& generation,
    std::string& diagnostics)
{
    const bool owns_buffers = std::ranges::any_of(
        generation.resource_plan.buffers, [](const auto& buffer) {
            return buffer.lifetime != R5RenderGraphBufferLifetime::External;
        });
    if (!owns_buffers)
        return true;
    if (!api_.create_buffer_resource || !api_.destroy_buffer_resource ||
        !api_.allocate_memory || !api_.free_memory || !api_.create_buffer ||
        !api_.get_buffer_memory_requirements || !api_.bind_buffer_memory)
    {
        diagnostics = "Graph buffer materialization is missing its Vulkan call table";
        return false;
    }

    std::vector<R5RenderGraphTransientRange> transients;
    std::vector<std::size_t> transient_buffers;
    for (const R5RenderGraphBufferResourcePlan& planned :
        generation.resource_plan.buffers)
    {
        if (planned.lifetime == R5RenderGraphBufferLifetime::External)
            continue;
        if (planned.element_size == 0 || planned.element_capacity == 0 ||
            planned.element_capacity >
                std::numeric_limits<VkDeviceSize>::max() / planned.element_size)
        {
            diagnostics = "Graph buffer '" + planned.source +
                "' has an invalid element capacity";
            return false;
        }
        R5RenderGraphVulkanBufferResource resource;
        resource.source = planned.source;
        resource.lifetime = planned.lifetime;
        resource.size = static_cast<VkDeviceSize>(planned.element_size) *
            planned.element_capacity;
        if ((planned.usage & R5RenderGraphBufferStorage) != 0)
            resource.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if ((planned.usage & R5RenderGraphBufferIndirect) != 0)
            resource.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
        if ((planned.usage & R5RenderGraphBufferTransferDestination) != 0)
            resource.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (resource.usage == 0)
        {
            diagnostics = "Graph buffer '" + planned.source +
                "' has no Vulkan usage";
            return false;
        }
        const std::string prefix = graph_debug_prefix(generation.generation);
        if (planned.lifetime != R5RenderGraphBufferLifetime::Persistent)
        {
            generation.buffers.push_back(std::move(resource));
            // The transfer that clears a counter does not wait for earlier
            // frames, so each frame has its own.
            if ((planned.usage & R5RenderGraphBufferTransferDestination) == 0)
            {
                R5RenderGraphVulkanBufferResource& created = generation.buffers.back();
                created.buffers.resize(1, VK_NULL_HANDLE);
                const VkBufferCreateInfo buffer_info = {
                    .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                    .size = created.size,
                    .usage = created.usage,
                    .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                };
                const VkResult result = api_.create_buffer(
                    device_, &buffer_info, nullptr, &created.buffers[0]);
                if (result != VK_SUCCESS)
                {
                    diagnostics = "Graph buffer resource creation failed for '" +
                        planned.source + "' with VkResult " +
                        std::to_string(static_cast<int>(result));
                    return false;
                }
                set_debug_name(api_, device_, VK_OBJECT_TYPE_BUFFER,
                    created.buffers[0], prefix + ".buffer." + planned.source);
                transient_buffers.push_back(generation.buffers.size() - 1);
                transients.push_back({.first_node = planned.first_node,
                    .last_node = planned.last_node});
                api_.get_buffer_memory_requirements(
                    device_, created.buffers[0], &transients.back().requirements);
                continue;
            }
            if (!create_buffers(generation.buffers.back(), frames_in_flight_,
                    prefix, diagnostics))
            {
                return false;
            }
            continue;
        }
        // The source is for captures.
        resource.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        const auto kept = std::ranges::find_if(persistent_buffers_,
            [&resource](const R5RenderGraphVulkanBufferResource& existing) {
                return existing.source == resource.source &&
                    existing.size == resource.size &&
                    existing.usage == resource.usage;
            });
        if (kept != persistent_buffers_.end())
        {
            generation.buffers.push_back(*kept);
            continue;
        }
        persistent_buffers_.push_back(std::move(resource));
        if (!create_buffers(persistent_buffers_.back(), 1U, prefix, diagnostics))
        {
            persistent_buffers_.pop_back();
            return false;
        }
        uncleared_buffers_.push_back(persistent_buffers_.back().buffers[0]);
        generation.buffers.push_back(persistent_buffers_.back());
    }
    if (!bind_transients(generation, transients, "transient graph buffers",
            [&](std::size_t index, const R5VulkanAllocation& memory, VkDeviceSize offset) {
                return api_.bind_buffer_memory(api_.memory_context, &memory, offset,
                    generation.buffers[transient_buffers[index]].buffers[0]);
            }, diagnostics))
    {
        return false;
    }

    std::vector<R5RenderGraphVulkanDescriptorWrite> writes;
    for (const R5RenderGraphBufferDescriptorPlan& descriptor :
        generation.resource_plan.buffer_descriptors)
    {
        const auto resource = std::ranges::find(generation.buffers,
            descriptor.source, &R5RenderGraphVulkanBufferResource::source);
        if (resource == generation.buffers.end())
            continue;
        for (std::uint32_t frame = 0; frame < frames_in_flight_; ++frame)
        {
            R5RenderGraphVulkanDescriptorWrite write;
            write.descriptor_set = descriptor.descriptor_set;
            write.frame_index = frame;
            write.node_id = descriptor.node_id;
            write.binding = descriptor.binding;
            write.kind = descriptor.kind;
            write.buffer = {resource->for_frame(frame), 0, resource->size};
            writes.push_back(std::move(write));
        }
    }
    return write(generation, writes, false, diagnostics);
}

bool R5RenderGraphVulkanLayoutOwner::materialize_graphics_pipelines(
    R5RenderGraphVulkanLayoutGeneration& generation,
    std::string& diagnostics)
{
    if (generation.vulkan_rendering_plan.nodes.empty())
        return true;
    if (!api_.create_shader_module || !api_.destroy_shader_module ||
        !api_.create_graphics_pipelines || !api_.destroy_pipeline)
    {
        diagnostics =
            "Graph pipeline materialization is missing its Vulkan call table";
        return false;
    }

    for (const R5RenderGraphVulkanGraphicsNodePlan& planned :
        generation.vulkan_rendering_plan.nodes)
    {
        if (planned.operation == R5RenderGraphGraphicsOperation::DrawUi)
            continue;
        const auto handles = std::ranges::find(
            generation.nodes, planned.node_id,
            &R5RenderGraphVulkanNodeLayouts::node_id);
        if (handles == generation.nodes.end() ||
            handles->pipeline == VK_NULL_HANDLE || planned.stages.empty() ||
            planned.stages.size() > 2 ||
            planned.stages[0].stage != R5ShaderStage::Vertex ||
            (planned.stages.size() == 2 &&
                planned.stages[1].stage != R5ShaderStage::Fragment) ||
            (planned.color_attachment_formats.empty() &&
                !planned.depth_attachment))
        {
            diagnostics = "Graphics node '" + planned.node_id +
                "' has no compatible Vulkan layout or rendering contract";
            return false;
        }

        // common/present.hlsl and post/fullscreen_copy.hlsl declare these constants;
        // other shaders ignore them.
        const std::array<VkBool32, 2> present_constants = {
            std::ranges::any_of(planned.color_attachment_formats, [](VkFormat format) {
                return format == VK_FORMAT_B8G8R8A8_SRGB ||
                    format == VK_FORMAT_R8G8B8A8_SRGB;
            }),
            generation.resource_plan.scene_extent != R5RenderGraphExtent2D{}};
        constexpr std::array<VkSpecializationMapEntry, 2> present_entries = {{
            {.constantID = 0, .offset = 0, .size = sizeof(VkBool32)},
            {.constantID = 1, .offset = sizeof(VkBool32), .size = sizeof(VkBool32)}}};
        const VkSpecializationInfo present_specialization = {
            .mapEntryCount = present_entries.size(), .pMapEntries = present_entries.data(),
            .dataSize = sizeof(present_constants), .pData = present_constants.data()};

        std::array<VkShaderModule, 2> modules = {};
        std::array<VkPipelineShaderStageCreateInfo, 2> stages = {};
        const auto destroy_modules = [&]() noexcept {
            for (VkShaderModule module : modules)
            {
                if (module != VK_NULL_HANDLE)
                    api_.destroy_shader_module(device_, module, nullptr);
            }
        };
        for (std::size_t index = 0; index < planned.stages.size(); ++index)
        {
            const R5RenderGraphPipelineStagePlan& stage = planned.stages[index];
            if (stage.spirv.empty() ||
                stage.spirv.size() % sizeof(std::uint32_t) != 0 ||
                stage.entry_point.empty() ||
                (stage.stage != R5ShaderStage::Vertex &&
                    stage.stage != R5ShaderStage::Fragment))
            {
                destroy_modules();
                diagnostics = "Graphics node '" + planned.node_id +
                    "' has an invalid compiled shader stage";
                return false;
            }
            std::vector<std::uint32_t> words(
                stage.spirv.size() / sizeof(std::uint32_t));
            std::memcpy(words.data(), stage.spirv.data(), stage.spirv.size());
            const VkShaderModuleCreateInfo module_info = {
                .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                .codeSize = stage.spirv.size(),
                .pCode = words.data(),
            };
            const VkResult result = api_.create_shader_module(
                device_, &module_info, nullptr, &modules[index]);
            if (result != VK_SUCCESS)
            {
                destroy_modules();
                diagnostics = "vkCreateShaderModule failed for graphics node '" +
                    planned.node_id + "' with VkResult " +
                    std::to_string(static_cast<int>(result));
                return false;
            }
            const char* stage_name = stage.stage == R5ShaderStage::Vertex ?
                "vertex" : "fragment";
            set_debug_name(api_, device_, VK_OBJECT_TYPE_SHADER_MODULE,
                modules[index], graph_debug_prefix(generation.generation) +
                    ".node." + planned.node_id + ".shader." + stage_name +
                    "." + stage.source_identity + ":" + stage.entry_point);
            stages[index] = {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .stage = stage.stage == R5ShaderStage::Vertex ?
                    VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT,
                .module = modules[index],
                .pName = stage.entry_point.c_str(),
                .pSpecializationInfo = stage.stage == R5ShaderStage::Fragment ?
                    &present_specialization : nullptr,
            };
        }

        const VkPipelineVertexInputStateCreateInfo vertex_input = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        };
        const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
            .sType =
                VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
            .topology = planned.topology,
        };
        const VkPipelineViewportStateCreateInfo viewport = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
            .viewportCount = 1,
            .scissorCount = 1,
        };
        const VkPipelineRasterizationStateCreateInfo rasterization = {
            .sType =
                VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
            .polygonMode = VK_POLYGON_MODE_FILL,
            .cullMode = planned.cull_mode,
            .frontFace = planned.front_face,
            .lineWidth = 1.0f,
        };
        const VkPipelineMultisampleStateCreateInfo multisample = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
            .rasterizationSamples = planned.samples,
        };
        const VkPipelineDepthStencilStateCreateInfo depth_stencil = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
            .depthTestEnable = planned.depth_test_enable,
            .depthWriteEnable = planned.depth_write_enable,
            .depthCompareOp = planned.depth_compare_operation,
        };
        std::vector<VkPipelineColorBlendAttachmentState> blend_attachments(
            planned.color_attachment_formats.size());
        for (auto& attachment : blend_attachments)
        {
            attachment.blendEnable = planned.blend_enable;
            attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            attachment.dstColorBlendFactor =
                VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            attachment.colorBlendOp = VK_BLEND_OP_ADD;
            attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            attachment.dstAlphaBlendFactor =
                VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            if (planned.blend_mode == R5RenderGraphBlendMode::DualSource)
            {
                attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstColorBlendFactor = VK_BLEND_FACTOR_SRC1_COLOR;
                attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            }
            else if (planned.blend_mode == R5RenderGraphBlendMode::Additive)
            {
                attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            }
            attachment.alphaBlendOp = VK_BLEND_OP_ADD;
            attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
                VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                VK_COLOR_COMPONENT_A_BIT;
        }
        const VkPipelineColorBlendStateCreateInfo color_blend = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
            .attachmentCount =
                static_cast<std::uint32_t>(blend_attachments.size()),
            .pAttachments = blend_attachments.data(),
        };
        constexpr std::array dynamic_states = {
            VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        const VkPipelineDynamicStateCreateInfo dynamic = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
            .dynamicStateCount =
                static_cast<std::uint32_t>(dynamic_states.size()),
            .pDynamicStates = dynamic_states.data(),
        };
        const VkPipelineRenderingCreateInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
            .colorAttachmentCount = static_cast<std::uint32_t>(
                planned.color_attachment_formats.size()),
            .pColorAttachmentFormats =
                planned.color_attachment_formats.data(),
            .depthAttachmentFormat = planned.depth_attachment ?
                planned.depth_attachment->format : VK_FORMAT_UNDEFINED,
        };
        const VkGraphicsPipelineCreateInfo pipeline_info = {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pNext = &rendering,
            .stageCount = static_cast<std::uint32_t>(planned.stages.size()),
            .pStages = stages.data(),
            .pVertexInputState = &vertex_input,
            .pInputAssemblyState = &input_assembly,
            .pViewportState = &viewport,
            .pRasterizationState = &rasterization,
            .pMultisampleState = &multisample,
            .pDepthStencilState = &depth_stencil,
            .pColorBlendState = &color_blend,
            .pDynamicState = &dynamic,
            .layout = handles->pipeline,
            .renderPass = VK_NULL_HANDLE,
        };
        const VkResult result = api_.create_graphics_pipelines(device_,
            api_.pipeline_cache, 1, &pipeline_info, nullptr,
            &handles->graphics_pipeline);
        destroy_modules();
        if (result != VK_SUCCESS)
        {
            diagnostics = "vkCreateGraphicsPipelines failed for graphics node '" +
                planned.node_id + "' with VkResult " +
                std::to_string(static_cast<int>(result));
            return false;
        }
        set_debug_name(api_, device_, VK_OBJECT_TYPE_PIPELINE,
            handles->graphics_pipeline,
            graph_debug_prefix(generation.generation) + ".node." +
                planned.node_id + ".pipeline.graphics");
    }
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::materialize_compute_pipelines(
    R5RenderGraphVulkanLayoutGeneration& generation,
    std::string& diagnostics)
{
    if (generation.vulkan_rendering_plan.compute_nodes.empty())
        return true;
    if (!api_.create_shader_module || !api_.destroy_shader_module ||
        !api_.create_compute_pipelines || !api_.destroy_pipeline)
    {
        diagnostics =
            "Graph compute materialization is missing its Vulkan call table";
        return false;
    }

    for (const R5RenderGraphVulkanComputeNodePlan& planned :
        generation.vulkan_rendering_plan.compute_nodes)
    {
        const auto handles = std::ranges::find(generation.nodes,
            planned.node_id, &R5RenderGraphVulkanNodeLayouts::node_id);
        if (handles == generation.nodes.end() ||
            handles->pipeline == VK_NULL_HANDLE ||
            planned.stage.stage != R5ShaderStage::Compute ||
            planned.stage.spirv.empty() ||
            planned.stage.spirv.size() % sizeof(std::uint32_t) != 0)
        {
            diagnostics = "Compute node '" + planned.node_id +
                "' has no compatible Vulkan layout or shader";
            return false;
        }
        VkShaderModule module = VK_NULL_HANDLE;
        const VkShaderModuleCreateInfo module_info = {
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = planned.stage.spirv.size(),
            .pCode = reinterpret_cast<const std::uint32_t*>(
                planned.stage.spirv.data()),
        };
        VkResult result = api_.create_shader_module(
            device_, &module_info, nullptr, &module);
        if (result != VK_SUCCESS)
        {
            diagnostics = "vkCreateShaderModule failed for compute node '" +
                planned.node_id + "' with VkResult " +
                std::to_string(static_cast<int>(result));
            return false;
        }
        set_debug_name(api_, device_, VK_OBJECT_TYPE_SHADER_MODULE, module,
            graph_debug_prefix(generation.generation) + ".node." +
                planned.node_id + ".shader.compute." +
                planned.stage.source_identity + ":" +
                planned.stage.entry_point);
        const VkPipelineShaderStageCreateInfo stage = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT,
            .module = module,
            .pName = planned.stage.entry_point.c_str(),
        };
        const VkComputePipelineCreateInfo pipeline_info = {
            .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage = stage,
            .layout = handles->pipeline,
        };
        result = api_.create_compute_pipelines(device_, api_.pipeline_cache, 1,
            &pipeline_info, nullptr, &handles->compute_pipeline);
        api_.destroy_shader_module(device_, module, nullptr);
        if (result != VK_SUCCESS)
        {
            handles->compute_pipeline = VK_NULL_HANDLE;
            diagnostics = "vkCreateComputePipelines failed for node '" +
                planned.node_id + "' with VkResult " +
                std::to_string(static_cast<int>(result));
            return false;
        }
        set_debug_name(api_, device_, VK_OBJECT_TYPE_PIPELINE,
            handles->compute_pipeline,
            graph_debug_prefix(generation.generation) + ".node." +
                planned.node_id + ".pipeline.compute");
    }
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::write(
    R5RenderGraphVulkanLayoutGeneration& generation,
    std::span<const R5RenderGraphVulkanDescriptorWrite> writes, bool require_unused,
    std::string& diagnostics)
{
    diagnostics.clear();
    std::vector<VkWriteDescriptorSet> updates;
    std::vector<std::pair<R5RenderGraphVulkanBindlessTable*, std::uint32_t>> pending_claims;
    updates.reserve(writes.size());
    pending_claims.reserve(writes.size());
    for (const auto& write : writes)
    {
        const R5RenderGraphDescriptorSetLayout* layout = nullptr;
        VkDescriptorSet destination = VK_NULL_HANDLE;
        if (write.descriptor_set == 0)
        {
            if (!write.node_id.empty() || write.frame_index >= generation.frame_descriptors.size())
            {
                diagnostics = "Set 0 descriptor write has an invalid node or frame index";
                return false;
            }
            layout = &generation.resolved_plan.shared_sets[0];
            destination = generation.frame_descriptors[write.frame_index];
        }
        else if (write.descriptor_set == 1)
        {
            if (!write.node_id.empty() || write.frame_index != 0)
            {
                diagnostics = "Shared bindless set 1 descriptor writes must use frame index zero";
                return false;
            }
            layout = &generation.resolved_plan.shared_sets[1];
            destination = generation.material_descriptors;
        }
        else if (write.descriptor_set == 2)
        {
            const auto node_layout = std::ranges::find_if(generation.resolved_plan.nodes,
                [&](const auto& node) { return node.node_id == write.node_id; });
            const auto node_handles = std::ranges::find_if(generation.nodes,
                [&](const auto& node) { return node.node_id == write.node_id; });
            if (node_layout == generation.resolved_plan.nodes.end() ||
                node_handles == generation.nodes.end() ||
                write.frame_index >= node_handles->frame_descriptors.size())
            {
                diagnostics = "Set 2 descriptor write has an unknown node or frame index";
                return false;
            }
            layout = &node_layout->local_set;
            destination = node_handles->frame_descriptors[write.frame_index];
        }
        else
        {
            diagnostics = "Descriptor write targets a set outside the R5 ABI";
            return false;
        }

        const auto binding = std::ranges::find_if(layout->bindings,
            [&](const auto& candidate) { return candidate.binding == write.binding; });
        if (binding == layout->bindings.end() || binding->kind != write.kind ||
            write.array_element >= binding->descriptor_count)
        {
            diagnostics = "Descriptor write disagrees with the resolved shader layout";
            return false;
        }
        if (require_unused &&
            (binding->flags & R5RenderGraphDescriptorUpdateUnusedWhilePending) == 0)
        {
            diagnostics = "Active descriptor writes require update-unused-while-pending layout support";
            return false;
        }
        if (require_unused)
        {
            const auto table = std::ranges::find_if(generation.bindless_tables,
                [&](const auto& candidate) {
                    return candidate.binding == write.binding && candidate.kind == write.kind;
                });
            if (write.descriptor_set != 1 || table == generation.bindless_tables.end() ||
                write.array_element >= table->states.size() ||
                table->states[write.array_element] != 1)
            {
                diagnostics = "Active descriptor write does not target an allocated material slot";
                return false;
            }
        }
        else if (write.descriptor_set == 1)
        {
            const auto table = std::ranges::find_if(generation.bindless_tables,
                [&](const auto& candidate) {
                    return candidate.binding == write.binding && candidate.kind == write.kind;
                });
            if (table != generation.bindless_tables.end())
            {
                if (table->states[write.array_element] == 2)
                {
                    diagnostics = "Pending descriptor write targets a slot awaiting retirement";
                    return false;
                }
                pending_claims.emplace_back(&*table, write.array_element);
            }
        }
        const bool image_valid =
            (write.kind == R5SpirvDescriptorKind::Sampler &&
                write.image.sampler != VK_NULL_HANDLE) ||
            (write.kind == R5SpirvDescriptorKind::SampledImage &&
                write.image.imageView != VK_NULL_HANDLE &&
                write.image.imageLayout != VK_IMAGE_LAYOUT_UNDEFINED) ||
            (write.kind == R5SpirvDescriptorKind::StorageImage &&
                write.image.imageView != VK_NULL_HANDLE &&
                write.image.imageLayout == VK_IMAGE_LAYOUT_GENERAL) ||
            (write.kind == R5SpirvDescriptorKind::CombinedImageSampler &&
                write.image.sampler != VK_NULL_HANDLE &&
                write.image.imageView != VK_NULL_HANDLE &&
                write.image.imageLayout != VK_IMAGE_LAYOUT_UNDEFINED);
        const bool buffer_kind = write.kind == R5SpirvDescriptorKind::UniformBuffer ||
            write.kind == R5SpirvDescriptorKind::StorageBuffer;
        const bool buffer_valid = buffer_kind && write.buffer.buffer != VK_NULL_HANDLE &&
            write.buffer.range != 0;
        if (!image_valid && !buffer_valid)
        {
            diagnostics = "Descriptor write is missing the Vulkan resource required by its kind";
            return false;
        }
        const auto duplicate = std::ranges::find_if(updates, [&](const auto& update) {
            return update.dstSet == destination && update.dstBinding == write.binding &&
                update.dstArrayElement == write.array_element;
        });
        if (duplicate != updates.end())
        {
            diagnostics = "Descriptor batch writes the same destination slot more than once";
            return false;
        }
        if (require_unused &&
            std::ranges::any_of(generation.written_descriptors, [&](const auto& written) {
                return written.descriptor_set == destination && written.binding == write.binding &&
                    written.array_element == write.array_element;
            }))
        {
            diagnostics = "Active descriptor update targets an occupied slot";
            return false;
        }
        VkWriteDescriptorSet update = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = destination,
            .dstBinding = write.binding,
            .dstArrayElement = write.array_element,
            .descriptorCount = 1,
            .descriptorType = descriptor_type(write.kind),
        };
        if (buffer_kind)
            update.pBufferInfo = &write.buffer;
        else
            update.pImageInfo = &write.image;
        updates.push_back(update);
    }
    generation.written_descriptors.reserve(
        generation.written_descriptors.size() + updates.size());
    if (!updates.empty())
    {
        api_.update_descriptor_sets(device_, static_cast<std::uint32_t>(updates.size()),
            updates.data(), 0, nullptr);
    }
    for (const auto& update : updates)
    {
        const bool tracked = std::ranges::any_of(
            generation.written_descriptors, [&](const auto& written) {
                return written.descriptor_set == update.dstSet &&
                    written.binding == update.dstBinding &&
                    written.array_element == update.dstArrayElement;
            });
        if (!tracked)
        {
            generation.written_descriptors.push_back(
                {update.dstSet, update.dstBinding, update.dstArrayElement});
        }
    }
    for (const auto& [table, index] : pending_claims)
        table->states[index] = 1;
    return true;
}

void R5RenderGraphVulkanLayoutOwner::destroy(PipelineReload& reload) noexcept
{
    for (auto& node : reload.nodes)
    {
        if (node.graphics_pipeline != VK_NULL_HANDLE)
            api_.destroy_pipeline(device_, node.graphics_pipeline, nullptr);
        if (node.compute_pipeline != VK_NULL_HANDLE)
            api_.destroy_pipeline(device_, node.compute_pipeline, nullptr);
    }
    reload = {};
}

void R5RenderGraphVulkanLayoutOwner::destroy(
    R5RenderGraphVulkanLayoutGeneration& generation) noexcept
{
    if (generation.descriptor_pool != VK_NULL_HANDLE)
        api_.destroy_descriptor_pool(device_, generation.descriptor_pool, nullptr);
    for (auto& image : generation.images)
    {
        if (image.persistent)
            continue;
        if (image.views[0] != VK_NULL_HANDLE)
            api_.destroy_image_view(device_, image.views[0], nullptr);
        api_.destroy_image_resource(
            api_.memory_context, &image.images[0], &image.memory);
    }
    for (auto& buffer : generation.buffers)
    {
        if (buffer.lifetime == R5RenderGraphBufferLifetime::Persistent)
            continue;
        for (std::size_t index = 0; index < buffer.buffers.size(); ++index)
        {
            R5VulkanAllocation shared;
            api_.destroy_buffer_resource(api_.memory_context, &buffer.buffers[index],
                buffer.memories.empty() ? &shared : &buffer.memories[index]);
        }
    }
    for (R5VulkanAllocation& memory : generation.transient_memories)
    {
        if (memory)
            api_.free_memory(api_.memory_context, &memory);
    }
    for (auto& node : generation.nodes)
    {
        if (node.graphics_pipeline != VK_NULL_HANDLE)
            api_.destroy_pipeline(
                device_, node.graphics_pipeline, nullptr);
        if (node.compute_pipeline != VK_NULL_HANDLE)
            api_.destroy_pipeline(
                device_, node.compute_pipeline, nullptr);
        if (node.pipeline != VK_NULL_HANDLE)
            api_.destroy_pipeline_layout(device_, node.pipeline, nullptr);
        if (node.local_set != VK_NULL_HANDLE)
            api_.destroy_descriptor_set_layout(device_, node.local_set, nullptr);
    }
    for (VkDescriptorSetLayout set : generation.shared_sets)
    {
        if (set != VK_NULL_HANDLE)
            api_.destroy_descriptor_set_layout(device_, set, nullptr);
    }
    generation = {};
}

void R5RenderGraphVulkanLayoutOwner::collect_material_slots(
    R5RenderGraphVulkanLayoutGeneration& generation) noexcept
{
    for (auto& table : generation.bindless_tables)
    {
        for (std::size_t index = 0; table.retiring != 0 && index < table.states.size(); ++index)
        {
            if (table.states[index] != 2 ||
                table.retire_after[index] > completed_submission_serial_)
            {
                continue;
            }
            table.states[index] = 0;
            --table.retiring;
            table.retire_after[index] = 0;
            const auto keep = std::remove_if(generation.written_descriptors.begin(),
                generation.written_descriptors.end(), [&](const auto& written) {
                    return written.descriptor_set == generation.material_descriptors &&
                        written.binding == table.binding &&
                        written.array_element == index;
                });
            generation.written_descriptors.erase(keep, generation.written_descriptors.end());
        }
    }
}

void R5RenderGraphVulkanLayoutOwner::collect_completed() noexcept
{
    collect_material_slots(active_);
    collect_material_slots(kept_);
    const auto keep = std::remove_if(retired_.begin(), retired_.end(), [&](auto& retired) {
        if (retired.retire_after > completed_submission_serial_)
            return false;
        destroy(retired.generation);
        return true;
    });
    retired_.erase(keep, retired_.end());
    const auto pipeline_keep = std::remove_if(retired_pipelines_.begin(),
        retired_pipelines_.end(), [&](auto& retired) {
            if (retired.retire_after > completed_submission_serial_)
                return false;
            for (VkPipeline pipeline : retired.pipelines)
                api_.destroy_pipeline(device_, pipeline, nullptr);
            return true;
        });
    retired_pipelines_.erase(pipeline_keep, retired_pipelines_.end());
}
} // namespace xray::render::r5
