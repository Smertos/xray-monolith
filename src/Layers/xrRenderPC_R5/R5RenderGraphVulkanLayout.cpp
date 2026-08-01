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
    return std::min(kind_share, limits.per_stage_resources / runtime_bindings);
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
        properties.limits.maxPushConstantsSize,
    };
}

R5RenderGraphVulkanLayoutOwner::R5RenderGraphVulkanLayoutOwner(VkDevice device,
    R5RenderGraphVulkanLayoutApi api, R5RenderGraphVulkanDescriptorLimits limits,
    R5RenderGraphBindlessCapacities capacities)
    : device_(device), api_(api), limits_(limits), capacities_(capacities)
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
        !api_.destroy_pipeline_layout)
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
    return true;
}

void R5RenderGraphVulkanLayoutOwner::destroy(
    R5RenderGraphVulkanLayoutGeneration& generation) noexcept
{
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
