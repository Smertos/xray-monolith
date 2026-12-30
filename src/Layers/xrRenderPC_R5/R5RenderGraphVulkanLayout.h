#pragma once

#include "R5RenderGraphRendering.h"
#include "R5RenderGraphSynchronization.h"
#include "R5VulkanMemory.h"

#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
struct R5RenderGraphVulkanLayoutApi
{
    using CreateImageResource = VkResult (*)(void*,
        const VkImageCreateInfo*, const char*, VkImage*,
        R5VulkanAllocation*);
    using DestroyImageResource = void (*)(void*, VkImage*,
        R5VulkanAllocation*);
    using CreateBufferResource = VkResult (*)(void*,
        const VkBufferCreateInfo*, const char*, VkBuffer*,
        R5VulkanAllocation*);
    using DestroyBufferResource = void (*)(void*, VkBuffer*,
        R5VulkanAllocation*);

    using AllocateMemory = VkResult (*)(void*, const VkMemoryRequirements*,
        const char*, R5VulkanAllocation*);
    using FreeMemory = void (*)(void*, R5VulkanAllocation*);
    using BindImageMemory = VkResult (*)(void*, const R5VulkanAllocation*,
        VkDeviceSize, VkImage);
    using BindBufferMemory = VkResult (*)(void*, const R5VulkanAllocation*,
        VkDeviceSize, VkBuffer);

    PFN_vkCreateDescriptorSetLayout create_descriptor_set_layout = nullptr;
    PFN_vkDestroyDescriptorSetLayout destroy_descriptor_set_layout = nullptr;
    PFN_vkCreatePipelineLayout create_pipeline_layout = nullptr;
    PFN_vkDestroyPipelineLayout destroy_pipeline_layout = nullptr;
    PFN_vkCreateDescriptorPool create_descriptor_pool = nullptr;
    PFN_vkDestroyDescriptorPool destroy_descriptor_pool = nullptr;
    PFN_vkAllocateDescriptorSets allocate_descriptor_sets = nullptr;
    PFN_vkUpdateDescriptorSets update_descriptor_sets = nullptr;
    void* memory_context = nullptr;
    AllocateMemory allocate_memory = nullptr;
    FreeMemory free_memory = nullptr;
    PFN_vkCreateImage create_image = nullptr;
    PFN_vkGetImageMemoryRequirements get_image_memory_requirements = nullptr;
    BindImageMemory bind_image_memory = nullptr;
    PFN_vkCreateBuffer create_buffer = nullptr;
    PFN_vkGetBufferMemoryRequirements get_buffer_memory_requirements = nullptr;
    BindBufferMemory bind_buffer_memory = nullptr;
    CreateImageResource create_image_resource = nullptr;
    DestroyImageResource destroy_image_resource = nullptr;
    PFN_vkCreateImageView create_image_view = nullptr;
    PFN_vkDestroyImageView destroy_image_view = nullptr;
    CreateBufferResource create_buffer_resource = nullptr;
    DestroyBufferResource destroy_buffer_resource = nullptr;
    PFN_vkCreateShaderModule create_shader_module = nullptr;
    PFN_vkDestroyShaderModule destroy_shader_module = nullptr;
    VkPipelineCache pipeline_cache = VK_NULL_HANDLE;
    PFN_vkCreateGraphicsPipelines create_graphics_pipelines = nullptr;
    PFN_vkCreateComputePipelines create_compute_pipelines = nullptr;
    PFN_vkDestroyPipeline destroy_pipeline = nullptr;
    PFN_vkSetDebugUtilsObjectNameEXT set_debug_utils_object_name = nullptr;
};

struct R5RenderGraphVulkanDescriptorLimits
{
    std::uint32_t samplers = 0;
    std::uint32_t sampled_images = 0;
    std::uint32_t storage_images = 0;
    std::uint32_t uniform_buffers = 0;
    std::uint32_t storage_buffers = 0;
    std::uint32_t per_stage_resources = 0;
    std::uint32_t update_after_bind_descriptors = 0;
    std::uint32_t max_push_constants_size = 0;
};

struct R5RenderGraphBindlessCapacities
{
    std::uint32_t samplers = 2'048;
    // The last index of 16 bits is R5GpuNoTexture.
    std::uint32_t sampled_images = 65'535;
    std::uint32_t storage_images = 4'096;
    std::uint32_t uniform_buffers = 4'096;
    std::uint32_t storage_buffers = 65'536;
};

R5RenderGraphVulkanDescriptorLimits r5_render_graph_vulkan_descriptor_limits(
    const VkPhysicalDeviceProperties& properties,
    const VkPhysicalDeviceDescriptorIndexingProperties& descriptor_indexing) noexcept;

struct R5RenderGraphVulkanNodeLayouts
{
    std::string node_id;
    VkDescriptorSetLayout local_set = VK_NULL_HANDLE;
    VkPipelineLayout pipeline = VK_NULL_HANDLE;
    VkPipeline graphics_pipeline = VK_NULL_HANDLE;
    VkPipeline compute_pipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> frame_descriptors;
};

struct R5RenderGraphVulkanWrittenDescriptor
{
    VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
    std::uint32_t binding = 0;
    std::uint32_t array_element = 0;
};

struct R5RenderGraphVulkanBindlessTable
{
    std::uint32_t binding = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
    std::vector<std::uint8_t> states;
    std::vector<std::uint64_t> retire_after;
    // Slots in state 2, which wait for the GPU.
    std::uint32_t retiring = 0;
};

struct R5RenderGraphVulkanImageResource
{
    std::string source;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent = {};
    VkImageUsageFlags usage = 0;
    bool persistent = false;
    // One image and view, repeated for each frame.
    std::vector<VkImage> images;
    // Only persistent images have their own.
    R5VulkanAllocation memory;
    std::vector<VkImageView> views;
};

struct R5RenderGraphVulkanBufferResource
{
    std::string source;
    R5RenderGraphBufferLifetime lifetime =
        R5RenderGraphBufferLifetime::Transient;
    VkDeviceSize size = 0;
    VkBufferUsageFlags usage = 0;
    // One for all frames, except for the counters that a transfer clears.
    std::vector<VkBuffer> buffers;
    // Empty when the buffer lives in the shared memory of its generation.
    std::vector<R5VulkanAllocation> memories;

    VkBuffer for_frame(std::uint32_t frame) const noexcept
    {
        return buffers.size() == 1 ? buffers[0] :
            frame < buffers.size() ? buffers[frame] : VK_NULL_HANDLE;
    }
};

// One transient resource of a frame. Two of them can share memory when no node
// lies in the lifetimes of both.
struct R5RenderGraphTransientRange
{
    VkMemoryRequirements requirements = {};
    // Not 0 for images. Mesa turns the compression of an image off on Intel
    // Gen12 when its memory already belongs to an image of another format or
    // offset. So images share only if they are alike, and then all of it.
    std::uint32_t image_class = 0;
    std::uint32_t first_node = 0;
    std::uint32_t last_node = 0;
    VkDeviceSize offset = 0;
};

// Chooses the offsets and returns the memory that all ranges need together.
VkMemoryRequirements r5_place_render_graph_transients(
    std::span<R5RenderGraphTransientRange* const> ranges);

struct R5RenderGraphVulkanLayoutGeneration
{
    std::uint64_t generation = 0;
    // Counts the reloads of its shaders, which exchange pipelines.
    std::uint64_t pipeline_reloads = 0;
    // Swapchain extent and format the images and pipelines were created for.
    VkExtent2D extent = {};
    VkFormat external_present_format = VK_FORMAT_UNDEFINED;
    R5RenderGraphLayoutPlan resolved_plan;
    R5RenderGraphResourcePlan resource_plan;
    R5RenderGraphSynchronizationPlan synchronization_plan;
    R5RenderGraphRenderingPlan rendering_plan;
    R5RenderGraphVulkanRenderingPlan vulkan_rendering_plan;
    VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
    std::array<VkDescriptorSetLayout, 2> shared_sets = {};
    std::vector<VkDescriptorSet> frame_descriptors;
    VkDescriptorSet material_descriptors = VK_NULL_HANDLE;
    std::vector<R5RenderGraphVulkanNodeLayouts> nodes;
    std::vector<R5RenderGraphVulkanWrittenDescriptor> written_descriptors;
    std::vector<R5RenderGraphVulkanBindlessTable> bindless_tables;
    std::vector<R5RenderGraphVulkanImageResource> images;
    std::vector<R5RenderGraphVulkanBufferResource> buffers;
    // Shared by the transient images and buffers.
    std::vector<R5VulkanAllocation> transient_memories;
};

struct R5RenderGraphBindlessSlot
{
    std::uint64_t generation = 0;
    std::uint32_t binding = 0;
    std::uint32_t array_element = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;

    explicit operator bool() const noexcept { return generation != 0; }
};

struct R5RenderGraphVulkanDescriptorWrite
{
    std::uint32_t descriptor_set = 0;
    std::uint32_t frame_index = 0;
    std::string node_id;
    std::uint32_t binding = 0;
    std::uint32_t array_element = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
    VkDescriptorImageInfo image = {};
    VkDescriptorBufferInfo buffer = {};
};

class R5RenderGraphVulkanLayoutOwner final
{
public:
    static constexpr std::uint32_t DefaultFramesInFlight = 2;

    R5RenderGraphVulkanLayoutOwner(VkDevice device, R5RenderGraphVulkanLayoutApi api,
        R5RenderGraphVulkanDescriptorLimits limits,
        R5RenderGraphBindlessCapacities capacities = {},
        std::uint32_t frames_in_flight = DefaultFramesInFlight);
    ~R5RenderGraphVulkanLayoutOwner();

    R5RenderGraphVulkanLayoutOwner(const R5RenderGraphVulkanLayoutOwner&) = delete;
    R5RenderGraphVulkanLayoutOwner& operator=(const R5RenderGraphVulkanLayoutOwner&) = delete;

    bool stage(const R5RenderGraphLayoutPlan& plan, std::string& diagnostics);
    bool stage(const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources, VkExtent2D extent,
        std::string& diagnostics);
    bool stage(const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources,
        const R5RenderGraphSynchronizationPlan& synchronization,
        VkExtent2D extent, std::string& diagnostics);
    bool stage(const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources,
        const R5RenderGraphSynchronizationPlan& synchronization,
        const R5RenderGraphRenderingPlan& rendering, VkExtent2D extent,
        VkFormat external_present_format, std::string& diagnostics);
    bool stage_pipeline_reload(const R5RenderGraphRenderingPlan& rendering,
        std::string& diagnostics);
    // With keep_active, switch_to_kept can bring the replaced graph back later. Every
    // other change of the active graph gives the kept one up, because the same change
    // would be missing there.
    bool publish_at_frame_boundary(bool keep_active = false);
    // Exchanges the active graph and the kept one. Fails if there is none for this
    // swapchain.
    bool switch_to_kept(VkExtent2D extent, VkFormat external_present_format);
    void forget_kept();
    bool publish_pipeline_reload_at_frame_boundary();
    bool notify_frame_submitted(std::uint32_t frame_index, std::string& diagnostics);
    bool notify_frame_fence_completed(std::uint32_t frame_index, std::string& diagnostics);
    bool allocate_material_slot(std::uint32_t binding, R5SpirvDescriptorKind kind,
        R5RenderGraphBindlessSlot& slot, std::string& diagnostics);
    bool release_material_slot(const R5RenderGraphBindlessSlot& slot,
        std::string& diagnostics);
    // For owners whose slot may outlive a graph switch. The descriptor pool of a
    // retired generation already owns the slot, so there is nothing to release.
    bool release_material_slot_if_current(const R5RenderGraphBindlessSlot& slot,
        std::string& diagnostics);
    bool write_pending(std::span<const R5RenderGraphVulkanDescriptorWrite> writes,
        std::string& diagnostics);
    bool write_active_frame(std::uint32_t frame_index,
        std::span<const R5RenderGraphVulkanDescriptorWrite> writes,
        std::string& diagnostics);
    bool write_active_unused(std::span<const R5RenderGraphVulkanDescriptorWrite> writes,
        std::string& diagnostics);

    // Persistent buffers that no command has filled yet. The caller must zero
    // them before the next graph execution.
    std::vector<VkBuffer> take_uncleared_buffers();
    // Persistent depth images in an undefined layout. The caller must clear them
    // and leave them in the sampled layout before the next graph execution.
    std::vector<VkImage> take_uncleared_images();
    // Makes both return all of them. The GPU must not use them any more.
    void clear_persistent();

    const R5RenderGraphVulkanLayoutGeneration* active() const noexcept;
    const R5RenderGraphVulkanLayoutGeneration* pending() const noexcept;
    std::uint64_t last_submission_serial() const noexcept;
    std::uint64_t completed_submission_serial() const noexcept;

private:
    bool materialize(const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources,
        const R5RenderGraphSynchronizationPlan& synchronization,
        const R5RenderGraphRenderingPlan& rendering, VkExtent2D extent,
        VkFormat external_present_format,
        R5RenderGraphVulkanLayoutGeneration& generation, std::string& diagnostics);
    bool materialize_images(R5RenderGraphVulkanLayoutGeneration& generation,
        VkExtent2D extent, std::string& diagnostics);
    // Places the ranges, and calls bind(index, memory, offset) for each of them.
    template <typename Bind>
    bool bind_transients(R5RenderGraphVulkanLayoutGeneration& generation,
        std::vector<R5RenderGraphTransientRange>& ranges, const char* label,
        const Bind& bind, std::string& diagnostics);
    bool create_buffers(R5RenderGraphVulkanBufferResource& resource,
        std::uint32_t count, const std::string& debug_prefix,
        std::string& diagnostics);
    bool materialize_buffers(R5RenderGraphVulkanLayoutGeneration& generation,
        std::string& diagnostics);
    bool materialize_graphics_pipelines(
        R5RenderGraphVulkanLayoutGeneration& generation,
        std::string& diagnostics);
    bool materialize_compute_pipelines(
        R5RenderGraphVulkanLayoutGeneration& generation,
        std::string& diagnostics);
    bool write(R5RenderGraphVulkanLayoutGeneration& generation,
        std::span<const R5RenderGraphVulkanDescriptorWrite> writes,
        bool require_unused, std::string& diagnostics);
    void destroy(R5RenderGraphVulkanLayoutGeneration& generation) noexcept;
    void collect_completed() noexcept;
    void collect_material_slots(R5RenderGraphVulkanLayoutGeneration& generation) noexcept;

    struct RetiredGeneration
    {
        std::uint64_t retire_after = 0;
        R5RenderGraphVulkanLayoutGeneration generation;
    };

    struct PipelineReload
    {
        R5RenderGraphRenderingPlan rendering_plan;
        R5RenderGraphVulkanRenderingPlan vulkan_rendering_plan;
        std::vector<R5RenderGraphVulkanNodeLayouts> nodes;
    };

    struct RetiredPipelines
    {
        std::uint64_t retire_after = 0;
        std::vector<VkPipeline> pipelines;
    };

    void destroy(PipelineReload& reload) noexcept;

    VkDevice device_ = VK_NULL_HANDLE;
    R5RenderGraphVulkanLayoutApi api_;
    R5RenderGraphVulkanDescriptorLimits limits_;
    R5RenderGraphBindlessCapacities capacities_;
    std::uint32_t frames_in_flight_ = DefaultFramesInFlight;
    std::uint64_t next_generation_ = 1;
    std::uint64_t last_submission_serial_ = 0;
    std::uint64_t completed_submission_serial_ = 0;
    std::vector<std::uint64_t> frame_submission_serials_;
    R5RenderGraphVulkanLayoutGeneration active_;
    R5RenderGraphVulkanLayoutGeneration pending_;
    R5RenderGraphVulkanLayoutGeneration kept_;
    std::vector<RetiredGeneration> retired_;
    // Shared by all generations, so that their contents survive graph switches,
    // resizes, and reloads.
    std::vector<R5RenderGraphVulkanBufferResource> persistent_buffers_;
    std::vector<VkBuffer> uncleared_buffers_;
    std::vector<R5RenderGraphVulkanImageResource> persistent_images_;
    std::vector<VkImage> uncleared_images_;
    PipelineReload pending_pipeline_reload_;
    std::vector<RetiredPipelines> retired_pipelines_;
};
} // namespace xray::render::r5
