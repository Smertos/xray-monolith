#include "R5RenderGraphVulkanLayout.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace xray::render::r5
{
namespace
{
constexpr std::size_t DescriptorKindCount = 6;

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
      frames_in_flight_(frames_in_flight)
{
}

R5RenderGraphVulkanLayoutOwner::~R5RenderGraphVulkanLayoutOwner()
{
    destroy(pending_);
    destroy(active_);
    for (auto& generation : retired_)
        destroy(generation);
}

bool R5RenderGraphVulkanLayoutOwner::stage(
    const R5RenderGraphLayoutPlan& plan, std::string& diagnostics)
{
    R5RenderGraphVulkanLayoutGeneration candidate;
    if (!materialize(plan, candidate, diagnostics))
    {
        destroy(candidate);
        return false;
    }
    destroy(pending_);
    pending_ = std::move(candidate);
    return true;
}

bool R5RenderGraphVulkanLayoutOwner::publish_at_frame_boundary()
{
    if (pending_.shared_sets[0] == VK_NULL_HANDLE)
        return false;
    pending_.generation = next_generation_++;
    if (active_.shared_sets[0] != VK_NULL_HANDLE)
        retired_.push_back(std::move(active_));
    active_ = std::move(pending_);
    pending_ = {};
    return true;
}

void R5RenderGraphVulkanLayoutOwner::retire_through(std::uint64_t completed_generation)
{
    auto keep = std::remove_if(retired_.begin(), retired_.end(), [&](auto& generation) {
        if (generation.generation > completed_generation)
            return false;
        destroy(generation);
        return true;
    });
    retired_.erase(keep, retired_.end());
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

const R5RenderGraphVulkanLayoutGeneration* R5RenderGraphVulkanLayoutOwner::active() const noexcept
{
    return active_.shared_sets[0] == VK_NULL_HANDLE ? nullptr : &active_;
}

const R5RenderGraphVulkanLayoutGeneration* R5RenderGraphVulkanLayoutOwner::pending() const noexcept
{
    return pending_.shared_sets[0] == VK_NULL_HANDLE ? nullptr : &pending_;
}

bool R5RenderGraphVulkanLayoutOwner::materialize(const R5RenderGraphLayoutPlan& plan,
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

    const auto create_set = [&](const R5RenderGraphDescriptorSetLayout& set,
                                VkDescriptorSetLayout& handle) {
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
        return true;
    };

    for (std::size_t index = 0; index < generation.shared_sets.size(); ++index)
    {
        if (!create_set(generation.resolved_plan.shared_sets[index], generation.shared_sets[index]))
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
        if (!create_set(node.local_set, handles.local_set))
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
    for (auto& node : generation.nodes)
    {
        node.frame_descriptors.assign(allocated_set, allocated_set + frames_in_flight_);
        allocated_set += frames_in_flight_;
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
    updates.reserve(writes.size());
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
    return true;
}

void R5RenderGraphVulkanLayoutOwner::destroy(
    R5RenderGraphVulkanLayoutGeneration& generation) noexcept
{
    if (generation.descriptor_pool != VK_NULL_HANDLE)
        api_.destroy_descriptor_pool(device_, generation.descriptor_pool, nullptr);
    for (auto& node : generation.nodes)
    {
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
} // namespace xray::render::r5
