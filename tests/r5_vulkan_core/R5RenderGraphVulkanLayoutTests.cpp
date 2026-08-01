#include "R5RenderGraphVulkanLayout.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{
using namespace xray::render::r5;

struct SetCall
{
    VkDescriptorSetLayoutCreateFlags create_flags = 0;
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    std::vector<VkDescriptorBindingFlags> binding_flags;
};

struct FakeVulkan
{
    std::uintptr_t next_handle = 1;
    bool fail_pipeline = false;
    std::vector<SetCall> set_calls;
    std::vector<std::uint32_t> pipeline_set_counts;
    std::vector<VkDescriptorSetLayout> destroyed_sets;
    std::vector<VkPipelineLayout> destroyed_pipelines;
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
    node.push_constants.push_back(
        {0, 16, r5_shader_stage_bit(R5ShaderStage::Vertex)});
    plan.nodes.push_back(std::move(node));
    return plan;
}

R5RenderGraphVulkanLayoutOwner Owner()
{
    R5RenderGraphVulkanLayoutApi api = {CreateDescriptorSetLayout,
        DestroyDescriptorSetLayout, CreatePipelineLayout, DestroyPipelineLayout};
    R5RenderGraphVulkanDescriptorLimits limits;
    limits.samplers = 64;
    limits.sampled_images = 100;
    limits.storage_images = 32;
    limits.uniform_buffers = 32;
    limits.storage_buffers = 128;
    limits.per_stage_resources = 1'000;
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
    const auto limits = r5_render_graph_vulkan_descriptor_limits(properties, indexing);
    Require(limits.samplers == 10 && limits.sampled_images == 20 &&
            limits.storage_images == 30 && limits.uniform_buffers == 40 &&
            limits.storage_buffers == 50 && limits.per_stage_resources == 60 &&
            limits.max_push_constants_size == 256,
        "Vulkan descriptor-indexing properties did not map to the capacity policy");
}

void PublicationAndRetirementRespectGpuSafety()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    Require(owner.active()->generation == 1, "first publication has the wrong generation");
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    Require(owner.active()->generation == 2, "second publication has the wrong generation");
    Require(Fake.destroyed_sets.empty() && Fake.destroyed_pipelines.empty(),
        "replaced Vulkan layouts were destroyed before a GPU-safe retirement point");
    owner.retire_through(1);
    Require(Fake.destroyed_sets.size() == 3 && Fake.destroyed_pipelines.size() == 1,
        "GPU-safe retired generation was not fully destroyed");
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
    VulkanPropertiesMapToLayoutLimits();
    PublicationAndRetirementRespectGpuSafety();
    FailedStagePreservesPendingGeneration();
    return EXIT_SUCCESS;
}
