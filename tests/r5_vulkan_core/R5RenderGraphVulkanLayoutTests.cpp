#include "R5RenderGraphVulkanLayout.h"
#include "R5VulkanCore.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

namespace r5_render_graph_vulkan_layout_tests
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
    VkImageView image_view = VK_NULL_HANDLE;
    VkImageLayout image_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize buffer_range = 0;
};

struct ImageCall
{
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent3D extent = {};
    VkImageUsageFlags usage = 0;
};

struct BufferCall
{
    VkDeviceSize size = 0;
    VkBufferUsageFlags usage = 0;
};

struct ShaderModuleCall
{
    std::size_t code_size = 0;
    std::uint32_t magic = 0;
};

struct GraphicsPipelineCall
{
    std::vector<VkShaderStageFlagBits> shader_stages;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkRenderPass render_pass = VK_NULL_HANDLE;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
    std::vector<VkFormat> color_formats;
    std::vector<VkDynamicState> dynamic_states;
    VkBool32 blend_enable = VK_FALSE;
    VkBlendFactor source_color_blend = VK_BLEND_FACTOR_ZERO;
    VkBlendFactor destination_color_blend = VK_BLEND_FACTOR_ZERO;
    VkBlendFactor source_alpha_blend = VK_BLEND_FACTOR_ZERO;
    VkBlendFactor destination_alpha_blend = VK_BLEND_FACTOR_ZERO;
};

struct ComputePipelineCall
{
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::string entry_point;
};

struct DebugNameCall
{
    VkObjectType type = VK_OBJECT_TYPE_UNKNOWN;
    std::uint64_t handle = 0;
    std::string name;
};

struct FakeVulkan
{
    std::uintptr_t next_handle = 1;
    bool fail_pipeline = false;
    bool fail_graphics_pipeline = false;
    bool fail_allocation = false;
    bool fail_image = false;
    bool fail_shared_memory = false;
    bool fail_image_view = false;
    bool fail_debug_name = false;
    std::vector<SetCall> set_calls;
    std::vector<PoolCall> pool_calls;
    std::vector<std::vector<VkDescriptorSetLayout>> allocation_calls;
    std::vector<std::vector<UpdateCall>> update_calls;
    std::vector<std::uint32_t> pipeline_set_counts;
    std::vector<ImageCall> image_calls;
    std::vector<VkDeviceSize> shared_memory_sizes;
    std::vector<VkDeviceSize> image_offsets;
    std::vector<BufferCall> buffer_calls;
    std::vector<ShaderModuleCall> shader_module_calls;
    std::vector<GraphicsPipelineCall> graphics_pipeline_calls;
    std::vector<ComputePipelineCall> compute_pipeline_calls;
    std::vector<DebugNameCall> debug_name_calls;
    std::vector<VkDescriptorSetLayout> destroyed_sets;
    std::vector<VkPipelineLayout> destroyed_pipelines;
    std::vector<VkDescriptorPool> destroyed_pools;
    std::vector<VkImage> destroyed_images;
    std::vector<VkBuffer> destroyed_buffers;
    std::vector<std::uintptr_t> freed_memories;
    std::vector<VkImageView> destroyed_views;
    std::vector<VkShaderModule> destroyed_shader_modules;
    std::vector<VkPipeline> destroyed_graphics_pipelines;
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
        UpdateCall update;
        update.destination = writes[index].dstSet;
        update.binding = writes[index].dstBinding;
        update.array_element = writes[index].dstArrayElement;
        update.type = writes[index].descriptorType;
        if (writes[index].pImageInfo)
        {
            update.image_view = writes[index].pImageInfo->imageView;
            update.image_layout = writes[index].pImageInfo->imageLayout;
        }
        if (writes[index].pBufferInfo)
        {
            update.buffer = writes[index].pBufferInfo->buffer;
            update.buffer_range = writes[index].pBufferInfo->range;
        }
        call.push_back(update);
    }
    Fake.update_calls.push_back(std::move(call));
}

VKAPI_ATTR VkResult VKAPI_CALL CreateImage(VkDevice,
    const VkImageCreateInfo* info, const VkAllocationCallbacks*,
    VkImage* result)
{
    Fake.image_calls.push_back({info->format, info->extent, info->usage});
    *result = MakeHandle<VkImage>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyImage(
    VkDevice, VkImage image, const VkAllocationCallbacks*)
{
    Fake.destroyed_images.push_back(image);
}

VKAPI_ATTR void VKAPI_CALL GetImageMemoryRequirements(
    VkDevice, VkImage, VkMemoryRequirements* requirements)
{
    *requirements = {.size = 4096, .alignment = 256, .memoryTypeBits = 1};
}

VKAPI_ATTR VkResult VKAPI_CALL AllocateMemory(VkDevice,
    const VkMemoryAllocateInfo*, const VkAllocationCallbacks*,
    VkDeviceMemory* result)
{
    *result = MakeHandle<VkDeviceMemory>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL FreeMemory(
    VkDevice, VkDeviceMemory memory, const VkAllocationCallbacks*)
{
    Fake.freed_memories.push_back(
        reinterpret_cast<std::uintptr_t>(memory));
}

VKAPI_ATTR VkResult VKAPI_CALL BindImageMemory(
    VkDevice, VkImage, VkDeviceMemory, VkDeviceSize)
{
    return VK_SUCCESS;
}

VkResult AllocateSharedMemory(void*, const VkMemoryRequirements* requirements,
    const char*, R5VulkanAllocation* allocation)
{
    if (Fake.fail_shared_memory)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    Fake.shared_memory_sizes.push_back(requirements->size);
    allocation->handle = reinterpret_cast<VmaAllocation_T*>(Fake.next_handle++);
    return VK_SUCCESS;
}

void FreeSharedMemory(void*, R5VulkanAllocation* allocation)
{
    Fake.freed_memories.push_back(
        reinterpret_cast<std::uintptr_t>(allocation->handle));
    *allocation = {};
}

VkResult BindSharedImage(void*, const R5VulkanAllocation*, VkDeviceSize offset, VkImage)
{
    Fake.image_offsets.push_back(offset);
    return VK_SUCCESS;
}

VkResult BindSharedBuffer(void*, const R5VulkanAllocation*, VkDeviceSize, VkBuffer)
{
    return VK_SUCCESS;
}

VkResult CreateImageResource(void*, const VkImageCreateInfo* info,
    const char*, VkImage* image, R5VulkanAllocation* allocation)
{
    if (Fake.fail_image)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    const VkResult result = CreateImage(
        VK_NULL_HANDLE, info, nullptr, image);
    if (result == VK_SUCCESS)
        allocation->handle = reinterpret_cast<VmaAllocation_T*>(
            Fake.next_handle++);
    return result;
}

void DestroyImageResource(
    void*, VkImage* image, R5VulkanAllocation* allocation)
{
    if (*image != VK_NULL_HANDLE)
        Fake.destroyed_images.push_back(*image);
    if (*allocation)
        Fake.freed_memories.push_back(
            reinterpret_cast<std::uintptr_t>(allocation->handle));
    *image = VK_NULL_HANDLE;
    *allocation = {};
}

VKAPI_ATTR VkResult VKAPI_CALL CreateImageView(VkDevice,
    const VkImageViewCreateInfo*, const VkAllocationCallbacks*,
    VkImageView* result)
{
    if (Fake.fail_image_view)
        return VK_ERROR_INITIALIZATION_FAILED;
    *result = MakeHandle<VkImageView>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyImageView(
    VkDevice, VkImageView view, const VkAllocationCallbacks*)
{
    Fake.destroyed_views.push_back(view);
}

VKAPI_ATTR VkResult VKAPI_CALL CreateBuffer(VkDevice,
    const VkBufferCreateInfo* info, const VkAllocationCallbacks*,
    VkBuffer* result)
{
    Fake.buffer_calls.push_back({info->size, info->usage});
    *result = MakeHandle<VkBuffer>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyBuffer(
    VkDevice, VkBuffer buffer, const VkAllocationCallbacks*)
{
    Fake.destroyed_buffers.push_back(buffer);
}

VKAPI_ATTR void VKAPI_CALL GetBufferMemoryRequirements(
    VkDevice, VkBuffer, VkMemoryRequirements* requirements)
{
    *requirements = {.size = 2 * 1024 * 1024,
        .alignment = 256, .memoryTypeBits = 1};
}

VKAPI_ATTR VkResult VKAPI_CALL BindBufferMemory(
    VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize)
{
    return VK_SUCCESS;
}

VkResult CreateBufferResource(void*, const VkBufferCreateInfo* info,
    const char*, VkBuffer* buffer, R5VulkanAllocation* allocation)
{
    const VkResult result = CreateBuffer(
        VK_NULL_HANDLE, info, nullptr, buffer);
    if (result == VK_SUCCESS)
        allocation->handle = reinterpret_cast<VmaAllocation_T*>(
            Fake.next_handle++);
    return result;
}

void DestroyBufferResource(
    void*, VkBuffer* buffer, R5VulkanAllocation* allocation)
{
    if (*buffer != VK_NULL_HANDLE)
        Fake.destroyed_buffers.push_back(*buffer);
    if (*allocation)
        Fake.freed_memories.push_back(
            reinterpret_cast<std::uintptr_t>(allocation->handle));
    *buffer = VK_NULL_HANDLE;
    *allocation = {};
}

VKAPI_ATTR VkResult VKAPI_CALL CreateShaderModule(VkDevice,
    const VkShaderModuleCreateInfo* info, const VkAllocationCallbacks*,
    VkShaderModule* result)
{
    Fake.shader_module_calls.push_back(
        {info->codeSize, info->codeSize >= sizeof(std::uint32_t) ?
             info->pCode[0] : 0U});
    *result = MakeHandle<VkShaderModule>();
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyShaderModule(
    VkDevice, VkShaderModule module, const VkAllocationCallbacks*)
{
    Fake.destroyed_shader_modules.push_back(module);
}

VKAPI_ATTR VkResult VKAPI_CALL CreateGraphicsPipelines(VkDevice,
    VkPipelineCache, std::uint32_t count,
    const VkGraphicsPipelineCreateInfo* infos, const VkAllocationCallbacks*,
    VkPipeline* results)
{
    if (Fake.fail_graphics_pipeline)
        return VK_ERROR_INITIALIZATION_FAILED;
    for (std::uint32_t index = 0; index < count; ++index)
    {
        GraphicsPipelineCall call;
        for (std::uint32_t stage = 0; stage < infos[index].stageCount; ++stage)
            call.shader_stages.push_back(infos[index].pStages[stage].stage);
        call.layout = infos[index].layout;
        call.render_pass = infos[index].renderPass;
        call.topology = infos[index].pInputAssemblyState->topology;
        const auto* rendering = static_cast<const VkPipelineRenderingCreateInfo*>(
            infos[index].pNext);
        if (rendering && rendering->colorAttachmentCount != 0)
        {
            call.color_formats.assign(rendering->pColorAttachmentFormats,
                rendering->pColorAttachmentFormats +
                    rendering->colorAttachmentCount);
        }
        const auto* dynamic = infos[index].pDynamicState;
        if (dynamic && dynamic->dynamicStateCount != 0)
        {
            call.dynamic_states.assign(dynamic->pDynamicStates,
                dynamic->pDynamicStates + dynamic->dynamicStateCount);
        }
        const auto* color_blend = infos[index].pColorBlendState;
        if (color_blend && color_blend->attachmentCount != 0)
        {
            const auto& attachment = color_blend->pAttachments[0];
            call.blend_enable = attachment.blendEnable;
            call.source_color_blend = attachment.srcColorBlendFactor;
            call.destination_color_blend = attachment.dstColorBlendFactor;
            call.source_alpha_blend = attachment.srcAlphaBlendFactor;
            call.destination_alpha_blend = attachment.dstAlphaBlendFactor;
        }
        Fake.graphics_pipeline_calls.push_back(std::move(call));
        results[index] = MakeHandle<VkPipeline>();
    }
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateComputePipelines(VkDevice,
    VkPipelineCache, std::uint32_t count,
    const VkComputePipelineCreateInfo* infos, const VkAllocationCallbacks*,
    VkPipeline* results)
{
    for (std::uint32_t index = 0; index < count; ++index)
    {
        Fake.compute_pipeline_calls.push_back(
            {infos[index].layout, infos[index].stage.pName});
        results[index] = MakeHandle<VkPipeline>();
    }
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyPipeline(
    VkDevice, VkPipeline pipeline, const VkAllocationCallbacks*)
{
    Fake.destroyed_graphics_pipelines.push_back(pipeline);
}

VKAPI_ATTR VkResult VKAPI_CALL SetDebugUtilsObjectName(VkDevice,
    const VkDebugUtilsObjectNameInfoEXT* info)
{
    Fake.debug_name_calls.push_back(
        {info->objectType, info->objectHandle, info->pObjectName});
    return Fake.fail_debug_name ? VK_ERROR_UNKNOWN : VK_SUCCESS;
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

R5RenderGraphResourcePlan ImagePlan()
{
    R5RenderGraphResourcePlan plan;
    R5RenderGraphImageResourcePlan image;
    image.source = "graph.gbuffer.color";
    image.type = "image2d<scene_color>";
    image.format = R5RenderGraphImageFormat::Rgba16Float;
    image.lifetime = R5RenderGraphImageLifetime::Transient;
    image.usage = R5RenderGraphImageColorAttachment |
        R5RenderGraphImageStorage;
    plan.images.push_back(std::move(image));
    plan.image_descriptors.push_back({"gbuffer_opaque",
        "graph.gbuffer.color", 2, R5SpirvDescriptorKind::StorageImage});
    return plan;
}

R5RenderGraphLayoutPlan StorageBufferLayoutPlan()
{
    R5RenderGraphLayoutPlan plan = Plan();
    R5RenderGraphDescriptorBindingLayout draws;
    draws.semantic_source = "graph.cull.visible";
    draws.shader_resource_name = "visible";
    draws.binding = 4;
    draws.kind = R5SpirvDescriptorKind::StorageBuffer;
    draws.descriptor_count = 1;
    draws.stages = r5_shader_stage_bit(R5ShaderStage::Compute);
    plan.nodes[0].local_set.bindings.push_back(std::move(draws));
    return plan;
}

R5RenderGraphResourcePlan StorageBufferResourcePlan()
{
    R5RenderGraphResourcePlan plan;
    plan.buffers.push_back({"graph.cull.visible",
        "storage_buffer<R5DrawRecord>",
        R5RenderGraphBufferLifetime::Transient,
        R5RenderGraphBufferStorage | R5RenderGraphBufferIndirect,
        32, 65'536});
    plan.buffer_descriptors.push_back({"gbuffer_opaque",
        "graph.cull.visible", 4, R5SpirvDescriptorKind::StorageBuffer});
    return plan;
}

R5RenderGraphSynchronizationPlan SynchronizationPlan()
{
    R5RenderGraphSynchronizationPlan plan;
    R5RenderGraphNodeSynchronizationPlan node;
    node.node_id = "gbuffer_opaque";
    node.image_barriers.push_back({
        .source = "graph.gbuffer.color",
        .destination_stage_mask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        .destination_access_mask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        .new_layout = VK_IMAGE_LAYOUT_GENERAL,
    });
    plan.nodes.push_back(std::move(node));
    return plan;
}

R5RenderGraphRenderingPlan RenderingPlan()
{
    R5RenderGraphRenderingPlan plan;
    R5RenderGraphGraphicsNodePlan node;
    node.node_id = "gbuffer_opaque";
    const std::vector<std::byte> spirv = {std::byte{0x03},
        std::byte{0x02}, std::byte{0x23}, std::byte{0x07}};
    node.stages.push_back({R5ShaderStage::Vertex, "graph.hlsl",
        "vs_main", spirv});
    node.stages.push_back({R5ShaderStage::Fragment, "graph.hlsl",
        "ps_main", spirv});
    node.color_attachments.push_back({"graph.gbuffer.color", 0,
        R5RenderGraphImageFormat::Rgba16Float,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
    node.blend_enable = true;
    plan.nodes.push_back(std::move(node));
    return plan;
}

R5RenderGraphResourcePlan DepthImagePlan()
{
    R5RenderGraphResourcePlan plan;
    R5RenderGraphImageResourcePlan image;
    image.source = "graph.shadow.depth";
    image.type = "image2d<depth>";
    image.format = R5RenderGraphImageFormat::D32Float;
    image.lifetime = R5RenderGraphImageLifetime::Transient;
    image.usage = R5RenderGraphImageDepthAttachment;
    image.extent = {1024, 1024};
    plan.images.push_back(std::move(image));
    return plan;
}

R5RenderGraphRenderingPlan VertexOnlyDepthRenderingPlan()
{
    R5RenderGraphRenderingPlan plan;
    R5RenderGraphGraphicsNodePlan node;
    node.node_id = "gbuffer_opaque";
    const std::vector<std::byte> spirv = {std::byte{0x03},
        std::byte{0x02}, std::byte{0x23}, std::byte{0x07}};
    node.stages.push_back({R5ShaderStage::Vertex, "shadow.hlsl",
        "vs_shadow", spirv});
    node.depth_attachment = {"graph.shadow.depth",
        R5RenderGraphImageFormat::D32Float, VK_ATTACHMENT_LOAD_OP_CLEAR,
        VK_ATTACHMENT_STORE_OP_STORE,
        VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL};
    node.depth_test_enable = true;
    node.depth_write_enable = true;
    node.depth_compare_operation = VK_COMPARE_OP_LESS;
    plan.nodes.push_back(std::move(node));
    return plan;
}

R5RenderGraphVulkanLayoutOwner Owner(bool debug_names = true)
{
    R5RenderGraphVulkanLayoutApi api = {
        .create_descriptor_set_layout = CreateDescriptorSetLayout,
        .destroy_descriptor_set_layout = DestroyDescriptorSetLayout,
        .create_pipeline_layout = CreatePipelineLayout,
        .destroy_pipeline_layout = DestroyPipelineLayout,
        .create_descriptor_pool = CreateDescriptorPool,
        .destroy_descriptor_pool = DestroyDescriptorPool,
        .allocate_descriptor_sets = AllocateDescriptorSets,
        .update_descriptor_sets = UpdateDescriptorSets,
        .allocate_memory = AllocateSharedMemory,
        .free_memory = FreeSharedMemory,
        .create_image = CreateImage,
        .get_image_memory_requirements = GetImageMemoryRequirements,
        .bind_image_memory = BindSharedImage,
        .create_buffer = CreateBuffer,
        .get_buffer_memory_requirements = GetBufferMemoryRequirements,
        .bind_buffer_memory = BindSharedBuffer,
        .create_image_resource = CreateImageResource,
        .destroy_image_resource = DestroyImageResource,
        .create_image_view = CreateImageView,
        .destroy_image_view = DestroyImageView,
        .create_buffer_resource = CreateBufferResource,
        .destroy_buffer_resource = DestroyBufferResource,
        .create_shader_module = CreateShaderModule,
        .destroy_shader_module = DestroyShaderModule,
        .create_graphics_pipelines = CreateGraphicsPipelines,
        .create_compute_pipelines = CreateComputePipelines,
        .destroy_pipeline = DestroyPipeline,
        .set_debug_utils_object_name =
            debug_names ? SetDebugUtilsObjectName : nullptr,
    };
    R5RenderGraphVulkanDescriptorLimits limits;
    limits.samplers = 64;
    limits.sampled_images = 100;
    limits.storage_images = 32;
    limits.uniform_buffers = 32;
    limits.storage_buffers = 128;
    limits.per_stage_resources = 1'000;
    limits.update_after_bind_descriptors = 1'000;
    limits.max_push_constants_size = 128;
    return R5RenderGraphVulkanLayoutOwner(MakeHandle<VkDevice>(), api,
        limits, {}, R5RenderGraphVulkanLayoutOwner::DefaultFramesInFlight);
}

bool HasDebugName(VkObjectType type, const std::string& name)
{
    return std::ranges::any_of(Fake.debug_name_calls,
        [&](const DebugNameCall& call) {
            return call.type == type && call.handle != 0 && call.name == name;
        });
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

    const std::size_t updates_before_frame_write = Fake.update_calls.size();
    Require(owner.write_active_frame(0, writes, diagnostics), diagnostics);
    Require(Fake.update_calls.size() == updates_before_frame_write + 1,
        "completed frame-local descriptor update did not reach Vulkan");
    Require(owner.notify_frame_submitted(0, diagnostics), diagnostics);
    Require(!owner.write_active_frame(0, writes, diagnostics),
        "frame-local descriptor update was accepted while its fence was pending");
    Require(owner.notify_frame_fence_completed(0, diagnostics), diagnostics);
    Require(owner.write_active_frame(0, writes, diagnostics), diagnostics);
    writes[0].frame_index = 1;
    Require(!owner.write_active_frame(0, writes, diagnostics),
        "frame-local descriptor update targeted another frame slot");
    writes[0].frame_index = 0;
    writes[0].descriptor_set = 1;
    Require(!owner.write_active_frame(0, writes, diagnostics),
        "frame-local descriptor update targeted the shared material set");
}

void GraphBuffersAreSharedByFramesExceptForCounters()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(StorageBufferLayoutPlan(),
                StorageBufferResourcePlan(), {}, diagnostics), diagnostics);
    const auto* pending = owner.pending();
    Require(pending && pending->buffers.size() == 1 &&
            pending->buffers[0].buffers.size() == 1 &&
            pending->buffers[0].size == 32U * 65'536U,
        "frames in flight did not share the transient gameplay buffer");
    Require(Fake.buffer_calls.size() == 1 &&
            Fake.buffer_calls[0].size == 32U * 65'536U &&
            (Fake.buffer_calls[0].usage &
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) != 0 &&
            (Fake.buffer_calls[0].usage &
                VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT) != 0,
        "gameplay buffer lost its capacity or storage/indirect usage");
    Require(Fake.update_calls.size() == 1 &&
            Fake.update_calls[0].size() == 2 &&
            Fake.update_calls[0][0].destination ==
                pending->nodes[0].frame_descriptors[0] &&
            Fake.update_calls[0][1].destination ==
                pending->nodes[0].frame_descriptors[1] &&
            Fake.update_calls[0][0].buffer ==
                pending->buffers[0].buffers[0] &&
            Fake.update_calls[0][1].buffer ==
                pending->buffers[0].buffers[0],
        "gameplay buffer descriptors did not target the shared buffer");

    // A transfer clears a counter before the barriers of its node.
    Fake = {};
    auto counter_owner = Owner();
    R5RenderGraphResourcePlan counter = StorageBufferResourcePlan();
    counter.buffers[0].usage |= R5RenderGraphBufferTransferDestination;
    Require(counter_owner.stage(StorageBufferLayoutPlan(), counter, {}, diagnostics),
        diagnostics);
    pending = counter_owner.pending();
    Require(pending->buffers[0].buffers.size() == 2 &&
            Fake.update_calls[0][0].buffer == pending->buffers[0].buffers[0] &&
            Fake.update_calls[0][1].buffer == pending->buffers[0].buffers[1],
        "frames in flight shared a counter that a transfer clears");
}

void PersistentRainResourcesUseFixedExtentAndOneBuffer()
{
    Fake = {};
    auto owner = Owner();
    R5RenderGraphLayoutPlan layout = StorageBufferLayoutPlan();
    layout.nodes[0].local_set.bindings[0].semantic_source =
        "rain_simulate.drops";
    layout.nodes[0].local_set.bindings[0].shader_resource_name = "drops";

    R5RenderGraphResourcePlan resources;
    R5RenderGraphImageResourcePlan rain_map;
    rain_map.source = "rain_occlusion.depth";
    rain_map.type = "image2d<depth>";
    rain_map.format = R5RenderGraphImageFormat::D32Float;
    rain_map.lifetime = R5RenderGraphImageLifetime::Transient;
    rain_map.usage = R5RenderGraphImageDepthAttachment |
        R5RenderGraphImageSampled;
    rain_map.extent = {512, 512};
    resources.images.push_back(rain_map);
    resources.buffers.push_back({"rain_simulate.drops",
        "storage_buffer<R5RainDropRecord>",
        R5RenderGraphBufferLifetime::Persistent,
        R5RenderGraphBufferStorage, 80, 2'500});
    resources.buffer_descriptors.push_back({"gbuffer_opaque",
        "rain_simulate.drops", 4,
        R5SpirvDescriptorKind::StorageBuffer});

    std::string diagnostics;
    Require(owner.stage(layout, resources, {}, diagnostics), diagnostics);
    const auto* pending = owner.pending();
    Require(pending && pending->images.size() == 1 &&
            pending->buffers.size() == 1 &&
            pending->images[0].extent.width == 512 &&
            pending->images[0].extent.height == 512 &&
            pending->buffers[0].buffers.size() == 1,
        "rain resources did not retain a fixed map and one persistent buffer");
    Require(Fake.image_calls.size() == 1 &&
            Fake.image_calls[0].extent.width == 512 &&
            Fake.image_calls[0].extent.height == 512 &&
            Fake.buffer_calls.size() == 1,
        "rain resources used the frame extent or one buffer per frame slot");
    Require(Fake.update_calls.size() == 1 &&
            Fake.update_calls[0].size() == 2 &&
            Fake.update_calls[0][0].buffer ==
                pending->buffers[0].buffers[0] &&
            Fake.update_calls[0][1].buffer ==
                pending->buffers[0].buffers[0],
        "persistent rain descriptors did not share one buffer");

    // A resize, reload, or graph switch must not lose what the buffer holds.
    const VkBuffer drops = pending->buffers[0].buffers[0];
    Require(owner.take_uncleared_buffers() == std::vector{drops} &&
            owner.take_uncleared_buffers().empty(),
        "a new persistent buffer must be reported for clearing exactly once");
    Require(owner.publish_at_frame_boundary() &&
            owner.stage(layout, resources, {}, diagnostics) &&
            owner.pending()->buffers[0].buffers[0] == drops &&
            Fake.buffer_calls.size() == 1 && owner.take_uncleared_buffers().empty(),
        "the next graph generation did not keep the persistent buffer");
}

R5RenderGraphResourcePlan PersistentAtlasPlan()
{
    R5RenderGraphResourcePlan resources;
    R5RenderGraphImageResourcePlan atlas;
    atlas.source = "shadow_clear.depth";
    atlas.type = "image2d<depth>";
    atlas.format = R5RenderGraphImageFormat::D32Float;
    atlas.lifetime = R5RenderGraphImageLifetime::Persistent;
    atlas.usage = R5RenderGraphImageDepthAttachment | R5RenderGraphImageSampled;
    atlas.extent = {512, 256};
    resources.images.push_back(atlas);
    return resources;
}

// Shadow maps that stay valid live in one image for all frames.
void PersistentImagesAreSharedAndKept()
{
    Fake = {};
    auto owner = Owner();
    const R5RenderGraphResourcePlan resources = PersistentAtlasPlan();
    std::string diagnostics;
    Require(owner.stage(StorageBufferLayoutPlan(), resources, {}, diagnostics), diagnostics);
    const auto* pending = owner.pending();
    Require(pending && pending->images.size() == 1 && Fake.image_calls.size() == 1 &&
            pending->images[0].images.size() > 1 &&
            std::ranges::count(pending->images[0].images, pending->images[0].images[0]) ==
                std::ranges::ssize(pending->images[0].images) &&
            (Fake.image_calls[0].usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0,
        "a persistent image must exist once and be ready for its first clear");
    const VkImage image = pending->images[0].images[0];
    Require(owner.take_uncleared_images() == std::vector{image} &&
            owner.take_uncleared_images().empty(),
        "a new persistent image must be reported for clearing exactly once");
    Require(owner.publish_at_frame_boundary() &&
            owner.stage(StorageBufferLayoutPlan(), resources, {}, diagnostics) &&
            owner.pending()->images[0].images[0] == image &&
            Fake.image_calls.size() == 1 && owner.take_uncleared_images().empty(),
        "the next graph generation did not keep the persistent image");
}

void FailedPersistentImageIsNotKept()
{
    for (const bool fail_view : {false, true})
    {
        Fake = {};
        auto owner = Owner();
        const R5RenderGraphResourcePlan resources = PersistentAtlasPlan();
        std::string diagnostics;
        (fail_view ? Fake.fail_image_view : Fake.fail_image) = true;
        Require(!owner.stage(StorageBufferLayoutPlan(), resources, {}, diagnostics) &&
                owner.take_uncleared_images().empty() &&
                Fake.destroyed_images.size() == (fail_view ? 1U : 0U),
            "a failed persistent image was not rolled back");
        Fake.fail_image = Fake.fail_image_view = false;
        Require(owner.stage(StorageBufferLayoutPlan(), resources, {}, diagnostics), diagnostics);
        const auto& atlas = owner.pending()->images[0];
        Require(atlas.images[0] != VK_NULL_HANDLE && atlas.views[0] != VK_NULL_HANDLE &&
                owner.take_uncleared_images() == std::vector{atlas.images[0]},
            "a retry used the persistent image of the failed attempt");
    }
}

void ComputeNodesMaterializeAgainstTheirGraphLayouts()
{
    Fake = {};
    auto owner = Owner();
    R5RenderGraphRenderingPlan rendering;
    const std::vector<std::byte> spirv = {std::byte{0x03},
        std::byte{0x02}, std::byte{0x23}, std::byte{0x07}};
    rendering.compute_nodes.push_back({"gbuffer_opaque",
        {R5ShaderStage::Compute, "cull.hlsl", "cs_cull", spirv}});
    std::string diagnostics;
    Require(owner.stage(StorageBufferLayoutPlan(),
                StorageBufferResourcePlan(), {}, rendering, {1, 1},
                VK_FORMAT_UNDEFINED, diagnostics), diagnostics);
    const auto* pending = owner.pending();
    Require(pending && pending->nodes[0].compute_pipeline != VK_NULL_HANDLE &&
            pending->vulkan_rendering_plan.compute_nodes.size() == 1 &&
            Fake.compute_pipeline_calls.size() == 1 &&
            Fake.compute_pipeline_calls[0].layout ==
                pending->nodes[0].pipeline &&
            Fake.compute_pipeline_calls[0].entry_point == "cs_cull",
        "compute shader did not materialize against its set 0/1/2 layout");
}

void VertexOnlyDepthPipelineUsesExactlyOneShaderStage()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), DepthImagePlan(), {},
                VertexOnlyDepthRenderingPlan(), {1, 1}, VK_FORMAT_UNDEFINED,
                diagnostics),
        diagnostics);
    Require(Fake.graphics_pipeline_calls.size() == 1 &&
            Fake.graphics_pipeline_calls[0].shader_stages ==
                std::vector<VkShaderStageFlagBits>{VK_SHADER_STAGE_VERTEX_BIT},
        "vertex-only depth pipeline passed an uninitialized fragment stage");
}

void GraphImagesMaterializeAndRetireWithTheirGeneration()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    const VkExtent2D extent = {1280, 720};
    const R5RenderGraphSynchronizationPlan synchronization =
        SynchronizationPlan();
    const R5RenderGraphRenderingPlan rendering = RenderingPlan();
    Require(owner.stage(Plan(), ImagePlan(), synchronization, rendering,
                extent, VK_FORMAT_B8G8R8A8_SRGB, diagnostics),
        diagnostics);
    const auto* pending = owner.pending();
    Require(pending && pending->images.size() == 1 &&
            pending->images[0].images ==
                std::vector(2, pending->images[0].images[0]) &&
            pending->images[0].views ==
                std::vector(2, pending->images[0].views[0]) &&
            pending->synchronization_plan == synchronization &&
            pending->rendering_plan == rendering &&
            pending->vulkan_rendering_plan.nodes.size() == 1 &&
            pending->vulkan_rendering_plan.nodes[0].render_area.extent.width ==
                extent.width &&
            pending->vulkan_rendering_plan.nodes[0].color_attachment_formats[0] ==
                VK_FORMAT_R16G16B16A16_SFLOAT,
        "frames in flight did not share the transient graph image");
    Require(pending->nodes[0].graphics_pipeline != VK_NULL_HANDLE &&
            Fake.shader_module_calls.size() == 2 &&
            Fake.shader_module_calls[0].magic == 0x07230203 &&
            Fake.destroyed_shader_modules.size() == 2 &&
            Fake.graphics_pipeline_calls.size() == 1 &&
            Fake.graphics_pipeline_calls[0].layout ==
                pending->nodes[0].pipeline &&
            Fake.graphics_pipeline_calls[0].render_pass == VK_NULL_HANDLE &&
            Fake.graphics_pipeline_calls[0].topology ==
                VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST &&
            Fake.graphics_pipeline_calls[0].color_formats ==
                std::vector<VkFormat>{VK_FORMAT_R16G16B16A16_SFLOAT} &&
            Fake.graphics_pipeline_calls[0].dynamic_states ==
                std::vector<VkDynamicState>{VK_DYNAMIC_STATE_VIEWPORT,
                    VK_DYNAMIC_STATE_SCISSOR} &&
            Fake.graphics_pipeline_calls[0].blend_enable == VK_TRUE &&
            Fake.graphics_pipeline_calls[0].source_color_blend ==
                VK_BLEND_FACTOR_SRC_ALPHA &&
            Fake.graphics_pipeline_calls[0].destination_color_blend ==
                VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA &&
            Fake.graphics_pipeline_calls[0].source_alpha_blend ==
                VK_BLEND_FACTOR_ONE &&
            Fake.graphics_pipeline_calls[0].destination_alpha_blend ==
                VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        "graph pipeline was not created for dynamic rendering");
    Require(Fake.image_calls.size() == 1 &&
            Fake.image_calls[0].format == VK_FORMAT_R16G16B16A16_SFLOAT &&
            Fake.image_calls[0].extent.width == extent.width &&
            Fake.image_calls[0].extent.height == extent.height &&
            (Fake.image_calls[0].usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) != 0 &&
            (Fake.image_calls[0].usage & VK_IMAGE_USAGE_STORAGE_BIT) != 0,
        "graph image Vulkan format, extent, or usage changed");
    Require(Fake.update_calls.size() == 1 &&
            Fake.update_calls[0].size() == 2 &&
            Fake.update_calls[0][0].destination ==
                pending->nodes[0].frame_descriptors[0] &&
            Fake.update_calls[0][1].destination ==
                pending->nodes[0].frame_descriptors[1] &&
            Fake.update_calls[0][0].image_view == pending->images[0].views[0] &&
            Fake.update_calls[0][1].image_view == pending->images[0].views[1] &&
            Fake.update_calls[0][0].image_layout == VK_IMAGE_LAYOUT_GENERAL,
        "graph image descriptors did not target the shared view");

    Require(owner.publish_at_frame_boundary(),
        "graph image generation did not publish");
    Require(owner.notify_frame_submitted(0, diagnostics) &&
            owner.notify_frame_submitted(1, diagnostics), diagnostics);
    const VkExtent2D resized_extent = {1920, 1080};
    Require(owner.stage(Plan(), ImagePlan(), synchronization, rendering,
                resized_extent, VK_FORMAT_B8G8R8A8_SRGB, diagnostics) &&
            owner.publish_at_frame_boundary(), diagnostics);
    Require(Fake.image_calls.size() == 2 &&
            Fake.image_calls[1].extent.width == resized_extent.width &&
            Fake.image_calls[1].extent.height == resized_extent.height,
        "restaged graph images did not adopt the resized frame extent");
    Require(owner.active()->vulkan_rendering_plan.nodes[0]
                .render_area.extent.width == resized_extent.width &&
            owner.active()->vulkan_rendering_plan.nodes[0]
                .render_area.extent.height == resized_extent.height,
        "restaged dynamic-rendering plan did not adopt the resized extent");
    Require(Fake.destroyed_images.empty() && Fake.destroyed_views.empty() &&
            Fake.freed_memories.empty(),
        "replaced graph images retired before frame fences completed");
    Require(owner.notify_frame_fence_completed(0, diagnostics) &&
            owner.notify_frame_fence_completed(1, diagnostics), diagnostics);
    Require(Fake.destroyed_images.size() == 1 &&
            Fake.destroyed_views.size() == 1 &&
            Fake.freed_memories.size() == 1,
        "graph images did not retire with their descriptor generation");
}

void GraphObjectsReceiveSemanticDebugNamesWithoutOwningCorrectness()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), ImagePlan(), SynchronizationPlan(),
                RenderingPlan(), {1280, 720}, VK_FORMAT_B8G8R8A8_SRGB,
                diagnostics), diagnostics);
    Require(HasDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT,
                "r5.rg.g1.descriptor_set_layout.frame") &&
            HasDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT,
                "r5.rg.g1.descriptor_set_layout.material") &&
            HasDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT,
                "r5.rg.g1.node.gbuffer_opaque.descriptor_set_layout.local") &&
            HasDebugName(VK_OBJECT_TYPE_PIPELINE_LAYOUT,
                "r5.rg.g1.node.gbuffer_opaque.pipeline_layout") &&
            HasDebugName(VK_OBJECT_TYPE_DESCRIPTOR_POOL,
                "r5.rg.g1.descriptor_pool") &&
            HasDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET,
                "r5.rg.g1.descriptor_set.frame[0]") &&
            HasDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET,
                "r5.rg.g1.descriptor_set.material") &&
            HasDebugName(VK_OBJECT_TYPE_DESCRIPTOR_SET,
                "r5.rg.g1.node.gbuffer_opaque.descriptor_set.local[1]") &&
            HasDebugName(VK_OBJECT_TYPE_IMAGE,
                "r5.rg.g1.image.graph.gbuffer.color") &&
            HasDebugName(VK_OBJECT_TYPE_IMAGE_VIEW,
                "r5.rg.g1.image.graph.gbuffer.color.view") &&
            HasDebugName(VK_OBJECT_TYPE_SHADER_MODULE,
                "r5.rg.g1.node.gbuffer_opaque.shader.vertex.graph.hlsl:vs_main") &&
            HasDebugName(VK_OBJECT_TYPE_PIPELINE,
                "r5.rg.g1.node.gbuffer_opaque.pipeline.graphics"),
        "graph objects did not receive stable semantic debug names");

    Fake = {};
    Fake.fail_debug_name = true;
    auto compute_owner = Owner();
    R5RenderGraphRenderingPlan compute_rendering;
    const std::vector<std::byte> spirv = {std::byte{0x03},
        std::byte{0x02}, std::byte{0x23}, std::byte{0x07}};
    compute_rendering.compute_nodes.push_back({"gbuffer_opaque",
        {R5ShaderStage::Compute, "cull.hlsl", "cs_cull", spirv}});
    Require(compute_owner.stage(StorageBufferLayoutPlan(),
                StorageBufferResourcePlan(), {}, compute_rendering, {1, 1},
                VK_FORMAT_UNDEFINED, diagnostics),
        "debug-name callback failure changed graph materialization: " +
            diagnostics);
    Require(HasDebugName(VK_OBJECT_TYPE_BUFFER,
                "r5.rg.g1.buffer.graph.cull.visible") &&
            HasDebugName(VK_OBJECT_TYPE_SHADER_MODULE,
                "r5.rg.g1.node.gbuffer_opaque.shader.compute.cull.hlsl:cs_cull") &&
            HasDebugName(VK_OBJECT_TYPE_PIPELINE,
                "r5.rg.g1.node.gbuffer_opaque.pipeline.compute"),
        "buffer or compute objects did not receive semantic debug names");

    Fake = {};
    auto unnamed_owner = Owner(false);
    Require(unnamed_owner.stage(Plan(), diagnostics),
        "an absent optional debug-name callback changed materialization: " +
            diagnostics);
    Require(Fake.debug_name_calls.empty(),
        "disabled debug naming unexpectedly called the extension");
}

void ShaderPipelineReloadPreservesGraphResourcesAndRetiresSafely()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    const VkExtent2D extent = {1280, 720};
    const auto synchronization = SynchronizationPlan();
    const auto rendering = RenderingPlan();
    Require(owner.stage(Plan(), ImagePlan(), synchronization, rendering,
                extent, VK_FORMAT_B8G8R8A8_SRGB, diagnostics) &&
            owner.publish_at_frame_boundary(), diagnostics);

    const auto* active = owner.active();
    const std::uint64_t generation = active->generation;
    const VkDescriptorPool descriptor_pool = active->descriptor_pool;
    const VkImage image = active->images[0].images[0];
    const VkPipelineLayout pipeline_layout = active->nodes[0].pipeline;
    const VkPipeline old_pipeline = active->nodes[0].graphics_pipeline;
    const std::size_t set_calls = Fake.set_calls.size();
    const std::size_t pool_calls = Fake.pool_calls.size();
    const std::size_t image_calls = Fake.image_calls.size();

    Require(owner.notify_frame_submitted(0, diagnostics) &&
            owner.notify_frame_submitted(1, diagnostics), diagnostics);
    auto recompiled = rendering;
    recompiled.nodes[0].stages[0].spirv.insert(
        recompiled.nodes[0].stages[0].spirv.end(), 4, std::byte{0});
    Require(owner.stage_pipeline_reload(recompiled, diagnostics), diagnostics);
    Require(owner.active()->nodes[0].graphics_pipeline == old_pipeline,
        "staged shader pipeline was published before the frame boundary");
    Require(Fake.set_calls.size() == set_calls &&
            Fake.pool_calls.size() == pool_calls &&
            Fake.image_calls.size() == image_calls,
        "shader-only reload recreated graph descriptors or images");
    Require(Fake.graphics_pipeline_calls.size() == 2 &&
            Fake.graphics_pipeline_calls.back().layout == pipeline_layout,
        "shader-only reload did not reuse the active pipeline layout");

    Require(owner.publish_pipeline_reload_at_frame_boundary(),
        "staged shader pipelines did not publish");
    active = owner.active();
    Require(active->generation == generation &&
            active->descriptor_pool == descriptor_pool &&
            active->images[0].images[0] == image &&
            active->nodes[0].pipeline == pipeline_layout &&
            active->nodes[0].graphics_pipeline != old_pipeline,
        "shader publication replaced graph-generation resources");
    Require(Fake.destroyed_graphics_pipelines.empty(),
        "replaced shader pipeline retired before frame fences completed");
    Require(owner.notify_frame_fence_completed(0, diagnostics) &&
            owner.notify_frame_fence_completed(1, diagnostics), diagnostics);
    Require(Fake.destroyed_graphics_pipelines ==
            std::vector<VkPipeline>{old_pipeline},
        "replaced shader pipeline did not retire after both frame fences");

    Fake.fail_graphics_pipeline = true;
    Require(!owner.stage_pipeline_reload(recompiled, diagnostics),
        "failed shader pipeline creation was accepted");
    Require(owner.active()->nodes[0].graphics_pipeline != old_pipeline,
        "failed shader reload changed the active pipeline");
}

void FailedGraphImageStagePreservesPreviousCandidate()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), ImagePlan(), {640, 480}, diagnostics), diagnostics);
    const VkImage retained = owner.pending()->images[0].images[0];
    Fake.fail_image_view = true;
    Require(!owner.stage(Plan(), ImagePlan(), {800, 600}, diagnostics),
        "injected graph image-view failure was accepted");
    Require(owner.pending() && owner.pending()->images[0].images[0] == retained,
        "failed graph image transaction replaced the previous candidate");
    Require(Fake.destroyed_images.size() == 1 &&
            Fake.freed_memories.size() == 1 && Fake.destroyed_views.empty(),
        "failed graph image transaction did not roll back partial ownership");
}

void TransientImagesShareMemoryOutsideTheirLifetimes()
{
    Fake = {};
    auto owner = Owner();
    R5RenderGraphResourcePlan resources;
    // The second overlaps the first, and the third overlaps only the second.
    // The last overlaps none, but has another format.
    for (const auto& [source, first, last] : {std::tuple{"a", 0U, 2U},
             std::tuple{"b", 2U, 5U}, std::tuple{"c", 3U, 6U}, std::tuple{"d", 7U, 8U}})
    {
        R5RenderGraphImageResourcePlan image = ImagePlan().images[0];
        image.source = source;
        image.first_node = first;
        image.last_node = last;
        if (image.source == "d")
            image.format = R5RenderGraphImageFormat::Rgba8Unorm;
        resources.images.push_back(std::move(image));
    }
    std::string diagnostics;
    Require(owner.stage(Plan(), resources, {640, 480}, diagnostics), diagnostics);
    Require(Fake.shared_memory_sizes == std::vector<VkDeviceSize>{3 * 4096} &&
            Fake.image_offsets == std::vector<VkDeviceSize>{0, 4096, 0, 8192},
        "transient images did not share memory exactly where their lifetimes and formats allow it");

    Fake.fail_shared_memory = true;
    Require(!owner.stage(Plan(), resources, {800, 600}, diagnostics) &&
            Fake.destroyed_images.size() == 4 && Fake.freed_memories.empty(),
        "a failed shared allocation was not rolled back");
}

void TransientRangesKeepTheirAlignmentAndNeverOverlap()
{
    // Sizes and lifetimes of different kinds, from a small fixed generator.
    std::uint32_t random = 1;
    const auto next = [&random](std::uint32_t limit) {
        random = random * 1'103'515'245U + 12'345U;
        return (random >> 16U) % limit;
    };
    for (int round = 0; round != 50; ++round)
    {
        std::vector<R5RenderGraphTransientRange> ranges(20);
        std::vector<R5RenderGraphTransientRange*> pointers;
        VkDeviceSize sum = 0;
        for (auto& range : ranges)
        {
            range.requirements = {.size = 1 + next(10'000),
                .alignment = VkDeviceSize{1} << next(9), .memoryTypeBits = 1};
            // Three kinds of images, and plain memory.
            range.image_class = next(4);
            if (range.image_class != 0)
            {
                range.requirements.size = 1'500 * range.image_class;
                range.requirements.alignment = 256;
            }
            range.first_node = next(30);
            range.last_node = range.first_node + next(10);
            sum += range.requirements.size + range.requirements.alignment;
            pointers.push_back(&range);
        }
        const VkMemoryRequirements total = r5_place_render_graph_transients(pointers);
        Require(total.size <= sum, "sharing memory needed more of it");
        for (const auto& left : ranges)
        {
            Require(left.offset % left.requirements.alignment == 0 &&
                    total.alignment % left.requirements.alignment == 0 &&
                    left.offset + left.requirements.size <= total.size,
                "a transient range left its memory or its alignment");
            for (const auto& right : ranges)
            {
                if (&left == &right ||
                    left.offset + left.requirements.size <= right.offset ||
                    right.offset + right.requirements.size <= left.offset)
                {
                    continue;
                }
                Require(left.last_node < right.first_node ||
                        right.last_node < left.first_node,
                    "two transient ranges used the same memory at the same time");
                Require(left.image_class == right.image_class &&
                        (left.image_class == 0 || left.offset == right.offset),
                    "two images shared memory without being alike");
            }
        }
    }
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

void SlotReleaseAfterAGraphSwitchLeavesTheNewGenerationAlone()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    R5RenderGraphBindlessSlot stale;
    Require(owner.allocate_material_slot(
        3, R5SpirvDescriptorKind::SampledImage, stale, diagnostics), diagnostics);
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    R5RenderGraphBindlessSlot current;
    Require(owner.allocate_material_slot(
        3, R5SpirvDescriptorKind::SampledImage, current, diagnostics), diagnostics);
    Require(current.array_element == stale.array_element,
        "both generations must use the same array element for this test");

    Require(owner.release_material_slot_if_current(stale, diagnostics),
        "releasing a slot of a replaced graph generation failed");
    Require(owner.release_material_slot_if_current(current, diagnostics),
        "the stale release also released the slot of the new generation");
    Require(!owner.release_material_slot_if_current(current, diagnostics),
        "a double release within the current generation went unnoticed");
}

void AKeptGraphComesBackWithItsSlots()
{
    Fake = {};
    auto owner = Owner();
    std::string diagnostics;
    const auto frame = [&] {
        Require(owner.notify_frame_submitted(0, diagnostics) &&
                owner.notify_frame_fence_completed(0, diagnostics), diagnostics);
    };
    const auto slot = [&] {
        R5RenderGraphBindlessSlot result;
        Require(owner.allocate_material_slot(
            3, R5SpirvDescriptorKind::SampledImage, result, diagnostics), diagnostics);
        return result;
    };
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    const VkDescriptorPool game = owner.active()->descriptor_pool;
    const R5RenderGraphBindlessSlot replaced = slot();
    const R5RenderGraphBindlessSlot unchanged = slot();
    frame();
    Require(!owner.switch_to_kept({}, VK_FORMAT_UNDEFINED), "a graph came back that was never kept");

    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(true), diagnostics);
    frame();
    Require(owner.active()->generation == 2 && Fake.destroyed_pools.empty(),
        "the kept graph was destroyed");
    Require(owner.release_material_slot_if_current(replaced, diagnostics), diagnostics);
    Require(!owner.release_material_slot_if_current(replaced, diagnostics),
        "a texture that is replaced while its graph is kept does not free its slot");
    frame();

    Require(!owner.switch_to_kept({16, 9}, VK_FORMAT_UNDEFINED) &&
            !owner.switch_to_kept({}, VK_FORMAT_R8G8B8A8_UNORM),
        "a graph came back for another swapchain");
    Require(owner.switch_to_kept({}, VK_FORMAT_UNDEFINED) && owner.active()->generation == 1 &&
            owner.active()->descriptor_pool == game,
        "the kept graph did not come back");
    Require(slot().array_element == replaced.array_element &&
            slot().array_element != unchanged.array_element,
        "the slots of the kept graph changed");

    owner.forget_kept();
    frame();
    Require(Fake.destroyed_pools.size() == 1 && Fake.destroyed_pools[0] != game &&
            !owner.switch_to_kept({}, VK_FORMAT_UNDEFINED),
        "the graph that nobody needs was not destroyed");

    // A new graph can have another size, so the kept one is out of date as well.
    Require(owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(true) &&
            owner.stage(Plan(), diagnostics) && owner.publish_at_frame_boundary(), diagnostics);
    frame();
    Require(Fake.destroyed_pools.size() == 3 && !owner.switch_to_kept({}, VK_FORMAT_UNDEFINED),
        "a graph stayed after the active one was made again");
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
} // namespace r5_render_graph_vulkan_layout_tests

int R5RenderGraphVulkanLayoutTests(int, char**)
{
    using namespace r5_render_graph_vulkan_layout_tests;

    RuntimeArraysAreResolvedAndMaterialized();
    DescriptorWritesValidateBeforeCommit();
    GraphBuffersAreSharedByFramesExceptForCounters();
    PersistentRainResourcesUseFixedExtentAndOneBuffer();
    PersistentImagesAreSharedAndKept();
    FailedPersistentImageIsNotKept();
    TransientImagesShareMemoryOutsideTheirLifetimes();
    TransientRangesKeepTheirAlignmentAndNeverOverlap();
    ComputeNodesMaterializeAgainstTheirGraphLayouts();
    VertexOnlyDepthPipelineUsesExactlyOneShaderStage();
    GraphImagesMaterializeAndRetireWithTheirGeneration();
    GraphObjectsReceiveSemanticDebugNamesWithoutOwningCorrectness();
    ShaderPipelineReloadPreservesGraphResourcesAndRetiresSafely();
    FailedGraphImageStagePreservesPreviousCandidate();
    VulkanPropertiesMapToLayoutLimits();
    DescriptorlessGraphStillCreatesAValidPool();
    PublicationAndRetirementRespectGpuSafety();
    BindlessSlotsWaitForBothFrameFences();
    SlotReleaseAfterAGraphSwitchLeavesTheNewGenerationAlone();
    AKeptGraphComesBackWithItsSlots();
    FailedAllocationRollsBackCandidatePool();
    FailedStagePreservesPendingGeneration();
    return EXIT_SUCCESS;
}
