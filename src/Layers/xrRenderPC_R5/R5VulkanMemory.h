#pragma once

#ifndef XR_MODULES
#include <vulkan/vulkan.h>
#endif

#include <array>
#include <cstdint>
#include <cstddef>

struct VmaAllocator_T;
struct VmaAllocation_T;

namespace xray::render::r5
{
enum class R5VulkanMemoryUsage : std::uint8_t
{
    Device,
    Upload,
    Readback,
};

struct R5VulkanAllocation
{
    constexpr R5VulkanAllocation() noexcept = default;
    constexpr R5VulkanAllocation(std::nullptr_t) noexcept {}

    VmaAllocation_T* handle = nullptr;
    void* mapped = nullptr;
    VkDeviceSize size = 0;
    VkMemoryPropertyFlags properties = 0;

    explicit operator bool() const noexcept { return handle != nullptr; }
    R5VulkanAllocation& operator=(std::nullptr_t) noexcept
    {
        handle = nullptr;
        mapped = nullptr;
        size = 0;
        properties = 0;
        return *this;
    }
    friend bool operator==(const R5VulkanAllocation& allocation,
        std::nullptr_t) noexcept
    {
        return !allocation;
    }
    friend bool operator!=(const R5VulkanAllocation& allocation,
        std::nullptr_t) noexcept
    {
        return static_cast<bool>(allocation);
    }
};

struct R5VulkanHeapBudget
{
    std::uint32_t block_count = 0;
    std::uint32_t allocation_count = 0;
    VkDeviceSize block_bytes = 0;
    VkDeviceSize allocation_bytes = 0;
    VkDeviceSize usage = 0;
    VkDeviceSize budget = 0;
};

class R5VulkanMemoryAllocator final
{
public:
    R5VulkanMemoryAllocator() = default;
    ~R5VulkanMemoryAllocator();

    R5VulkanMemoryAllocator(const R5VulkanMemoryAllocator&) = delete;
    R5VulkanMemoryAllocator& operator=(const R5VulkanMemoryAllocator&) = delete;

    VkResult initialize(VkInstance instance, VkPhysicalDevice physical_device,
        VkDevice device, std::uint32_t vulkan_api_version,
        bool memory_budget_enabled = false) noexcept;
    void shutdown() noexcept;
    bool valid() const noexcept;

    VkResult create_buffer(const VkBufferCreateInfo& create_info,
        R5VulkanMemoryUsage usage, const char* label, VkBuffer& buffer,
        R5VulkanAllocation& allocation) noexcept;
    VkResult create_image(const VkImageCreateInfo& create_info,
        R5VulkanMemoryUsage usage, const char* label, VkImage& image,
        R5VulkanAllocation& allocation) noexcept;
    VkResult allocate_for_buffer(VkBuffer buffer,
        R5VulkanMemoryUsage usage, const char* label,
        R5VulkanAllocation& allocation) noexcept;
    VkResult allocate_for_image(VkImage image,
        R5VulkanMemoryUsage usage, const char* label,
        R5VulkanAllocation& allocation) noexcept;
    // Memory for resources that share it. The caller places and binds them.
    VkResult allocate(const VkMemoryRequirements& requirements,
        R5VulkanMemoryUsage usage, const char* label,
        R5VulkanAllocation& allocation) noexcept;
    VkResult bind_buffer(const R5VulkanAllocation& allocation,
        VkDeviceSize offset, VkBuffer buffer) noexcept;
    VkResult bind_image(const R5VulkanAllocation& allocation,
        VkDeviceSize offset, VkImage image) noexcept;
    void free(R5VulkanAllocation& allocation) noexcept;
    void destroy_buffer(VkBuffer& buffer,
        R5VulkanAllocation& allocation) noexcept;
    void destroy_image(VkImage& image,
        R5VulkanAllocation& allocation) noexcept;

    VkResult flush(const R5VulkanAllocation& allocation,
        VkDeviceSize offset = 0,
        VkDeviceSize size = VK_WHOLE_SIZE) noexcept;
    VkResult invalidate(const R5VulkanAllocation& allocation,
        VkDeviceSize offset = 0,
        VkDeviceSize size = VK_WHOLE_SIZE) noexcept;
    VkResult map(R5VulkanAllocation& allocation, void** data) noexcept;
    void unmap(R5VulkanAllocation& allocation) noexcept;
    std::array<R5VulkanHeapBudget, VK_MAX_MEMORY_HEAPS>
        heap_budgets() const noexcept;

private:
    VmaAllocator_T* allocator_ = nullptr;
};
} // namespace xray::render::r5
