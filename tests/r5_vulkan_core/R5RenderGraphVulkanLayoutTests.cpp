#include "R5RenderGraphVulkanLayout.h"
#include "R5VulkanCore.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{
using namespace xray::render::r5;

static_assert(R5RenderGraphVulkanLayoutOwner::DefaultFramesInFlight ==
    VulkanCore::FramesInFlight);

struct SetCall
{
    VkDescriptorSetLayoutCreateFlags create_flags = 0;
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    std::vector<VkDescriptorBindingFlags> binding_flags;
};

struct PoolCall
{
    VkDescriptorPoolCreateFlags flags = 0;
    std::uint32_t max_sets = 0;
    std::vector<VkDescriptorPoolSize> sizes;
};

struct UpdateCall
{
    VkDescriptorSet destination = VK_NULL_HANDLE;
    std::uint32_t binding = 0;
    std::uint32_t array_element = 0;
    VkDescriptorType type = VK_DESCRIPTOR_TYPE_MAX_ENUM;
};

struct FakeVulkan
{
    std::uintptr_t next_handle = 1;
    bool fail_pipeline = false;
    bool fail_allocation = false;
    std::vector<SetCall> set_calls;
    std::vector<PoolCall> pool_calls;
    std::vector<std::vector<VkDescriptorSetLayout>> allocation_calls;
    std::vector<std::vector<UpdateCall>> update_calls;
    std::vector<std::uint32_t> pipeline_set_counts;
    std::vector<VkDescriptorSetLayout> destroyed_sets;
    std::vector<VkPipelineLayout> destroyed_pipelines;
    std::vector<VkDescriptorPool> destroyed_pools;
} Fake;

template <typename Handle>
Handle MakeHandle()
{
    return (Handle)Fake.next_handle++;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateDescriptorSetLayout(VkDevice,
    const VkDescriptorSetLayoutCreateInfo* info, const VkAllocationCallbacks*,
    VkDescriptorSetLayout* result)
{
    SetCall call;
    call.create_flags = info->flags;
    if (info->bindingCount != 0)
        call.bindings.assign(info->pBindings, info->pBindings + info->bindingCount);
    if (info->pNext)
    {
        const auto* flags = static_cast<const VkDescriptorSetLayoutBindingFlagsCreateInfo*>(
            info->pNext);
        call.binding_flags.assign(flags->pBindingFlags,
            flags->pBindingFlags + flags->bindingCount);
    }
    Fake.set_calls.push_back(std::move(call));
    *result = MakeHandle<VkDescriptorSetLayout>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyDescriptorSetLayout(
    VkDevice, VkDescriptorSetLayout layout, const VkAllocationCallbacks*)
{
    Fake.destroyed_sets.push_back(layout);
}

VKAPI_ATTR VkResult VKAPI_CALL CreatePipelineLayout(VkDevice,
    const VkPipelineLayoutCreateInfo* info, const VkAllocationCallbacks*, VkPipelineLayout* result)
{
    Fake.pipeline_set_counts.push_back(info->setLayoutCount);
    if (Fake.fail_pipeline)
        return VK_ERROR_INITIALIZATION_FAILED;
    *result = MakeHandle<VkPipelineLayout>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyPipelineLayout(
    VkDevice, VkPipelineLayout layout, const VkAllocationCallbacks*)
{
    Fake.destroyed_pipelines.push_back(layout);
}

VKAPI_ATTR VkResult VKAPI_CALL CreateDescriptorPool(VkDevice,
    const VkDescriptorPoolCreateInfo* info, const VkAllocationCallbacks*, VkDescriptorPool* result)
{
    PoolCall call;
    call.flags = info->flags;
    call.max_sets = info->maxSets;
    if (info->poolSizeCount != 0)
        call.sizes.assign(info->pPoolSizes, info->pPoolSizes + info->poolSizeCount);
    Fake.pool_calls.push_back(std::move(call));
    *result = MakeHandle<VkDescriptorPool>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyDescriptorPool(
    VkDevice, VkDescriptorPool pool, const VkAllocationCallbacks*)
{
    Fake.destroyed_pools.push_back(pool);
}

VKAPI_ATTR VkResult VKAPI_CALL AllocateDescriptorSets(
    VkDevice, const VkDescriptorSetAllocateInfo* info, VkDescriptorSet* results)
{
    Fake.allocation_calls.emplace_back(
        info->pSetLayouts, info->pSetLayouts + info->descriptorSetCount);
    if (Fake.fail_allocation)
        return VK_ERROR_OUT_OF_POOL_MEMORY;
    for (std::uint32_t index = 0; index < info->descriptorSetCount; ++index)
        results[index] = MakeHandle<VkDescriptorSet>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL UpdateDescriptorSets(VkDevice, std::uint32_t write_count,
    const VkWriteDescriptorSet* writes, std::uint32_t, const VkCopyDescriptorSet*)
{
    std::vector<UpdateCall> call;
    call.reserve(write_count);
    for (std::uint32_t index = 0; index < write_count; ++index)
    {
        call.push_back({writes[index].dstSet, writes[index].dstBinding,
            writes[index].dstArrayElement, writes[index].descriptorType});
    }
    Fake.update_calls.push_back(std::move(call));
}

[[noreturn]] void Fail(const std::string& message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void Require(bool condition, const std::string& message)
{
    if (!condition)
        Fail(message);
}

R5RenderGraphLayoutPlan Plan()
{
    R5RenderGraphLayoutPlan plan;
    plan.shared_sets = {{0, false, {}}, {1, true, {}}};
    R5RenderGraphDescriptorBindingLayout frame;
    frame.semantic_source = "builtin.frame.constants";
    frame.binding = 0;
    frame.kind = R5SpirvDescriptorKind::UniformBuffer;
    frame.descriptor_count = 1;
    frame.stages = r5_shader_stage_bit(R5ShaderStage::Vertex);
    plan.shared_sets[0].bindings.push_back(frame);
    R5RenderGraphDescriptorBindingLayout textures;
    textures.semantic_source = "material.textures";
    textures.binding = 3;
    textures.kind = R5SpirvDescriptorKind::SampledImage;
    textures.descriptor_count = 0;
    textures.stages = r5_shader_stage_bit(R5ShaderStage::Fragment);
    textures.flags = R5RenderGraphDescriptorPartiallyBound |
        R5RenderGraphDescriptorUpdateAfterBind |
        R5RenderGraphDescriptorUpdateUnusedWhilePending;
    plan.shared_sets[1].bindings.push_back(textures);

    R5RenderGraphNodeLayout node;
    node.node_id = "gbuffer_opaque";
    node.local_set.descriptor_set = 2;
    R5RenderGraphDescriptorBindingLayout target;
    target.semantic_source = "graph.gbuffer.color";
    target.shader_resource_name = "gbuffer_color";
    target.binding = 2;
    target.kind = R5SpirvDescriptorKind::StorageImage;
    target.descriptor_count = 1;
    target.stages = r5_shader_stage_bit(R5ShaderStage::Fragment);
    node.local_set.bindings.push_back(target);
    node.push_constants.push_back(
        {0, 16, r5_shader_stage_bit(R5ShaderStage::Vertex)});
    plan.nodes.push_back(std::move(node));
    return plan;
}

R5RenderGraphVulkanLayoutOwner Owner()
{
    R5RenderGraphVulkanLayoutApi api = {CreateDescriptorSetLayout,
        DestroyDescriptorSetLayout, CreatePipelineLayout, DestroyPipelineLayout,
        CreateDescriptorPool, DestroyDescriptorPool, AllocateDescriptorSets,
        UpdateDescriptorSets};
    R5RenderGraphVulkanDescriptorLimits limits;
    limits.samplers = 64;
    limits.sampled_images = 100;
    limits.storage_images = 32;
    limits.uniform_buffers = 32;
    limits.storage_buffers = 128;
    limits.per_stage_resources = 1'000;
    limits.update_after_bind_descriptors = 1'000;
    limits.max_push_constants_size = 128;
    return R5RenderGraphVulkanLayoutOwner(
        MakeHandle<VkDevice>(), api, limits);
}

void RuntimeArraysAreResolvedAndMaterialized()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics), diagnostics);
    Require(owner.pending() != nullptr && owner.active() == nullptr,
        "staged generation was published early");
    Require(Fake.set_calls.size() == 3, "expected shared sets 0/1 and one local set");
    const SetCall& material = Fake.set_calls[1];
    Require(material.bindings.size() == 1 && material.bindings[0].descriptorCount == 100,
        "runtime sampled-image capacity was not clamped to the device limit");
    Require((material.create_flags &
        VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT) != 0,
        "bindless set omitted update-after-bind pool compatibility");
    const VkDescriptorBindingFlags expected = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
        VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
        VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    Require(material.binding_flags.size() == 1 && material.binding_flags[0] == expected,
        "bindless Vulkan binding flags do not match the lowered ABI");
    Require(Fake.pipeline_set_counts.size() == 1 && Fake.pipeline_set_counts[0] == 3,
        "pipeline layout does not bind shared sets 0/1 and local set 2");
    Require(owner.pending()->resolved_plan.shared_sets[1].bindings[0].descriptor_count == 100,
        "resolved capacity was not retained for future descriptor allocation");
    Require(owner.pending()->frame_descriptors.size() == 2 &&
            owner.pending()->nodes[0].frame_descriptors.size() == 2,
        "frame and node-local descriptor sets were not double-buffered");
    Require(owner.pending()->material_descriptors != VK_NULL_HANDLE,
        "shared bindless material descriptor set was not allocated");
    Require(Fake.allocation_calls.size() == 1 && Fake.allocation_calls[0].size() == 5,
        "descriptor allocation did not use two set-0, one set-1, and two set-2 layouts");
    Require(Fake.pool_calls.size() == 1 && Fake.pool_calls[0].max_sets == 5 &&
            (Fake.pool_calls[0].flags & VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT) != 0,
        "descriptor pool does not match the double-buffered update-after-bind plan");
}

void DescriptorWritesValidateBeforeCommit()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics), diagnostics);
    const auto* pending = owner.pending();

    std::vector<R5RenderGraphVulkanDescriptorWrite> writes(3);
    writes[0].descriptor_set = 0;
    writes[0].frame_index = 1;
    writes[0].binding = 0;
    writes[0].kind = R5SpirvDescriptorKind::UniformBuffer;
    writes[0].buffer = {MakeHandle<VkBuffer>(), 0, 64};
    writes[1].descriptor_set = 1;
    writes[1].binding = 3;
    writes[1].array_element = 7;
    writes[1].kind = R5SpirvDescriptorKind::SampledImage;
    writes[1].image = {VK_NULL_HANDLE, MakeHandle<VkImageView>(),
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[2].descriptor_set = 2;
    writes[2].frame_index = 1;
    writes[2].node_id = "gbuffer_opaque";
    writes[2].binding = 2;
    writes[2].kind = R5SpirvDescriptorKind::StorageImage;
    writes[2].image = {VK_NULL_HANDLE, MakeHandle<VkImageView>(), VK_IMAGE_LAYOUT_GENERAL};
    Require(owner.write_pending(writes, diagnostics), diagnostics);
    Require(Fake.update_calls.size() == 1 && Fake.update_calls[0].size() == writes.size(),
        "validated descriptor batch was not committed in one Vulkan call");
    Require(Fake.update_calls[0][0].destination == pending->frame_descriptors[1] &&
            Fake.update_calls[0][1].destination == pending->material_descriptors &&
            Fake.update_calls[0][2].destination == pending->nodes[0].frame_descriptors[1],
        "descriptor write frequency resolved to the wrong Vulkan set");

    writes[2].binding = 99;
    Require(!owner.write_pending(writes, diagnostics),
        "batch containing an invalid descriptor binding was committed");
    Require(Fake.update_calls.size() == 1,
        "invalid descriptor batch partially updated Vulkan state");

    Require(owner.publish_at_frame_boundary(), "staged descriptor generation did not publish");
    R5RenderGraphBindlessSlot slot;
    Require(owner.allocate_material_slot(
        3, R5SpirvDescriptorKind::SampledImage, slot, diagnostics), diagnostics);
    writes.resize(1);
    writes[0].descriptor_set = 1;
    writes[0].frame_index = 0;
    writes[0].binding = 3;
    writes[0].array_element = slot.array_element;
    writes[0].kind = R5SpirvDescriptorKind::SampledImage;
    writes[0].image = {VK_NULL_HANDLE, MakeHandle<VkImageView>(),
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    Require(owner.write_active_unused(writes, diagnostics), diagnostics);
    Require(Fake.update_calls.size() == 2,
        "explicit active-unused bindless update did not reach Vulkan");
    Require(!owner.write_active_unused(writes, diagnostics),
        "active-unused write accepted an occupied bindless slot");
    Require(Fake.update_calls.size() == 2,
        "occupied active slot was updated before retirement");

    writes[0].array_element = 7;
    Require(!owner.write_active_unused(writes, diagnostics),
        "active write replaced a slot initialized before publication");

    writes[0].descriptor_set = 0;
    writes[0].frame_index = 0;
    writes[0].binding = 0;
    writes[0].array_element = 0;
    writes[0].kind = R5SpirvDescriptorKind::UniformBuffer;
    writes[0].buffer = {MakeHandle<VkBuffer>(), 0, 64};
    Require(!owner.write_active_unused(writes, diagnostics),
        "active write bypassed a binding without update-unused-while-pending support");
}

void VulkanPropertiesMapToLayoutLimits()
{
    VkPhysicalDeviceProperties properties = {};
    properties.limits.maxPushConstantsSize = 256;
    VkPhysicalDeviceDescriptorIndexingProperties indexing = {};
    indexing.maxDescriptorSetUpdateAfterBindSamplers = 11;
    indexing.maxPerStageDescriptorUpdateAfterBindSamplers = 10;
    indexing.maxDescriptorSetUpdateAfterBindSampledImages = 22;
    indexing.maxPerStageDescriptorUpdateAfterBindSampledImages = 20;
    indexing.maxDescriptorSetUpdateAfterBindStorageImages = 33;
    indexing.maxPerStageDescriptorUpdateAfterBindStorageImages = 30;
    indexing.maxDescriptorSetUpdateAfterBindUniformBuffers = 44;
    indexing.maxPerStageDescriptorUpdateAfterBindUniformBuffers = 40;
    indexing.maxDescriptorSetUpdateAfterBindStorageBuffers = 55;
    indexing.maxPerStageDescriptorUpdateAfterBindStorageBuffers = 50;
    indexing.maxPerStageUpdateAfterBindResources = 60;
    indexing.maxUpdateAfterBindDescriptorsInAllPools = 70;
    const auto limits = r5_render_graph_vulkan_descriptor_limits(properties, indexing);
    Require(limits.samplers == 10 && limits.sampled_images == 20 &&
            limits.storage_images == 30 && limits.uniform_buffers == 40 &&
            limits.storage_buffers == 50 && limits.per_stage_resources == 60 &&
            limits.update_after_bind_descriptors == 70 &&
            limits.max_push_constants_size == 256,
        "Vulkan descriptor-indexing properties did not map to the capacity policy");
}

void DescriptorlessGraphStillCreatesAValidPool()
{
    Fake = {};
    auto owner = Owner();
    R5RenderGraphLayoutPlan plan;
    plan.shared_sets = {{0, false, {}}, {1, false, {}}};
    std::string diagnostics;
    Require(owner.stage(plan, diagnostics), diagnostics);
    Require(Fake.pool_calls.size() == 1 && Fake.pool_calls[0].sizes.size() == 1 &&
            Fake.pool_calls[0].sizes[0].descriptorCount == 1,
        "descriptorless graph produced a Vulkan pool with no pool sizes");
    Require(owner.pending()->frame_descriptors.size() == 2 &&
            owner.pending()->material_descriptors != VK_NULL_HANDLE,
        "descriptorless graph did not retain the fixed set-frequency ABI");
}

void PublicationAndRetirementRespectGpuSafety()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    Require(owner.active()->generation == 1, "first publication has the wrong generation");
    Require(owner.notify_frame_submitted(0, diagnostics), diagnostics);
    Require(owner.notify_frame_submitted(1, diagnostics), diagnostics);
    Require(owner.last_submission_serial() == 2,
        "two frame submissions did not receive ordered serials");
    Require(!owner.notify_frame_submitted(0, diagnostics),
        "frame slot was resubmitted before its fence completed");
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    Require(owner.active()->generation == 2, "second publication has the wrong generation");
    Require(Fake.destroyed_sets.empty() && Fake.destroyed_pipelines.empty() &&
            Fake.destroyed_pools.empty(),
        "replaced Vulkan layouts were destroyed before a GPU-safe retirement point");
    Require(owner.notify_frame_fence_completed(0, diagnostics), diagnostics);
    Require(owner.completed_submission_serial() == 1,
        "first frame fence did not advance the completed serial");
    Require(Fake.destroyed_pools.empty(),
        "one of two frame fences retired a generation still used by the other frame");
    Require(owner.notify_frame_fence_completed(1, diagnostics), diagnostics);
    Require(owner.completed_submission_serial() == 2,
        "second frame fence did not complete the retired generation serial");
    Require(Fake.destroyed_sets.size() == 3 && Fake.destroyed_pipelines.size() == 1,
        "GPU-safe retired generation was not fully destroyed");
    Require(Fake.destroyed_pools.size() == 1,
        "GPU-safe retired descriptor pool was not destroyed");
}

void BindlessSlotsWaitForBothFrameFences()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);

    R5RenderGraphBindlessSlot first;
    Require(owner.allocate_material_slot(
        3, R5SpirvDescriptorKind::SampledImage, first, diagnostics), diagnostics);
    Require(first.array_element == 0, "first bindless allocation did not use slot zero");
    R5RenderGraphVulkanDescriptorWrite write;
    write.descriptor_set = 1;
    write.binding = 3;
    write.array_element = first.array_element;
    write.kind = R5SpirvDescriptorKind::SampledImage;
    write.image = {VK_NULL_HANDLE, MakeHandle<VkImageView>(),
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    Require(owner.write_active_unused(std::span{&write, 1}, diagnostics), diagnostics);

    Require(owner.notify_frame_submitted(0, diagnostics), diagnostics);
    Require(owner.notify_frame_submitted(1, diagnostics), diagnostics);
    Require(owner.release_material_slot(first, diagnostics), diagnostics);
    Require(!owner.release_material_slot(first, diagnostics),
        "bindless slot was released twice");

    R5RenderGraphBindlessSlot second;
    Require(owner.allocate_material_slot(
        3, R5SpirvDescriptorKind::SampledImage, second, diagnostics), diagnostics);
    Require(second.array_element == 1,
        "retired bindless slot was reused while two frames could reference it");
    Require(owner.notify_frame_fence_completed(0, diagnostics), diagnostics);
    R5RenderGraphBindlessSlot third;
    Require(owner.allocate_material_slot(
        3, R5SpirvDescriptorKind::SampledImage, third, diagnostics), diagnostics);
    Require(third.array_element == 2,
        "retired bindless slot was reused after only one frame fence completed");
    Require(owner.notify_frame_fence_completed(1, diagnostics), diagnostics);
    R5RenderGraphBindlessSlot reclaimed;
    Require(owner.allocate_material_slot(
        3, R5SpirvDescriptorKind::SampledImage, reclaimed, diagnostics), diagnostics);
    Require(reclaimed.array_element == first.array_element,
        "bindless slot was not reclaimed after both frame fences completed");
    write.array_element = reclaimed.array_element;
    write.image.imageView = MakeHandle<VkImageView>();
    Require(owner.write_active_unused(std::span{&write, 1}, diagnostics),
        "reclaimed slot retained its old descriptor occupancy");

    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    Require(!owner.release_material_slot(reclaimed, diagnostics),
        "slot handle from a replaced graph generation was accepted");
}

void FailedAllocationRollsBackCandidatePool()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics), diagnostics);
    const VkDescriptorPool pending = owner.pending()->descriptor_pool;
    Fake.fail_allocation = true;
    Require(!owner.stage(Plan(), diagnostics), "injected descriptor allocation failure was accepted");
    Require(owner.pending() != nullptr && owner.pending()->descriptor_pool == pending,
        "failed descriptor allocation replaced the staged generation");
    Require(Fake.destroyed_pools.size() == 1,
        "failed descriptor allocation did not roll back its candidate pool");
}

void FailedStagePreservesPendingGeneration()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics), diagnostics);
    const VkDescriptorSetLayout pending = owner.pending()->shared_sets[0];
    Fake.fail_pipeline = true;
    Require(!owner.stage(Plan(), diagnostics), "injected pipeline-layout failure was accepted");
    Require(owner.pending() != nullptr && owner.pending()->shared_sets[0] == pending,
        "failed transaction replaced the previously staged generation");
    Require(Fake.destroyed_sets.size() == 3,
        "partial Vulkan layout candidate was not rolled back exactly");
    Require(Fake.destroyed_pipelines.empty(),
        "failed pipeline creation produced a destroyable pipeline handle");
}
} // namespace

int main()
{
    RuntimeArraysAreResolvedAndMaterialized();
    DescriptorWritesValidateBeforeCommit();
    VulkanPropertiesMapToLayoutLimits();
    DescriptorlessGraphStillCreatesAValidPool();
    PublicationAndRetirementRespectGpuSafety();
    BindlessSlotsWaitForBothFrameFences();
    FailedAllocationRollsBackCandidatePool();
    FailedStagePreservesPendingGeneration();
    return EXIT_SUCCESS;
}
