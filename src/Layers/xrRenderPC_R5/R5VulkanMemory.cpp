#ifdef XR_MODULES
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <assert.h>
#include <inttypes.h>
import std.compat;
#endif
#include <volk.h>

#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#include <vk_mem_alloc.h>
#ifdef XR_MODULES
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure;
#endif

#ifndef XR_MODULES
#include "R5VulkanMemory.h"
#endif

namespace xray::render::r5
{
namespace
{
VmaAllocationCreateInfo allocation_create_info(
    R5VulkanMemoryUsage usage, bool resource_info_known) noexcept
{
    VmaAllocationCreateInfo info = {};
    if (!resource_info_known)
    {
        // vmaAllocateMemoryForBuffer/Image cannot infer resource usage, so
        // VMA_MEMORY_USAGE_AUTO* deliberately fails for these entry points.
        info.usage = VMA_MEMORY_USAGE_UNKNOWN;
        switch (usage)
        {
        case R5VulkanMemoryUsage::Device:
            info.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            break;
        case R5VulkanMemoryUsage::Upload:
            info.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
            info.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
            info.preferredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            break;
        case R5VulkanMemoryUsage::Readback:
            info.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
            info.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
            info.preferredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            break;
        }
        return info;
    }

    switch (usage)
    {
    case R5VulkanMemoryUsage::Device:
        info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        break;
    case R5VulkanMemoryUsage::Upload:
        info.usage = VMA_MEMORY_USAGE_AUTO;
        info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;
        break;
    case R5VulkanMemoryUsage::Readback:
        info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
        info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;
        info.preferredFlags = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        break;
    }
    return info;
}

R5VulkanAllocation describe_allocation(VmaAllocator allocator,
    VmaAllocation allocation, const VmaAllocationInfo& info) noexcept
{
    R5VulkanAllocation described;
    described.handle = allocation;
    described.mapped = info.pMappedData;
    described.size = info.size;
    vmaGetAllocationMemoryProperties(
        allocator, allocation, &described.properties);
    return described;
}
} // namespace

R5VulkanMemoryAllocator::~R5VulkanMemoryAllocator()
{
    shutdown();
}

VkResult R5VulkanMemoryAllocator::initialize(VkInstance instance,
    VkPhysicalDevice physical_device, VkDevice device,
    std::uint32_t vulkan_api_version, bool memory_budget_enabled) noexcept
{
    if (valid() || instance == VK_NULL_HANDLE ||
        physical_device == VK_NULL_HANDLE || device == VK_NULL_HANDLE)
    {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    VmaAllocatorCreateInfo create_info = {
        .flags = static_cast<VmaAllocatorCreateFlags>(
            VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT |
            (memory_budget_enabled ?
                VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT : 0U)),
        .physicalDevice = physical_device,
        .device = device,
        // The default of 256 MiB leaves hundreds of MiB unused, which integrated
        // GPUs take from system memory. Larger resources get their own block.
        .preferredLargeHeapBlockSize = 64U * 1024U * 1024U,
        .instance = instance,
        .vulkanApiVersion = vulkan_api_version,
    };
    VmaVulkanFunctions functions = {};
    const VkResult import_result =
        vmaImportVulkanFunctionsFromVolk(&create_info, &functions);
    if (import_result != VK_SUCCESS)
        return import_result;
    create_info.pVulkanFunctions = &functions;
    return vmaCreateAllocator(&create_info, &allocator_);
}

void R5VulkanMemoryAllocator::shutdown() noexcept
{
    if (allocator_)
        vmaDestroyAllocator(allocator_);
    allocator_ = nullptr;
}

bool R5VulkanMemoryAllocator::valid() const noexcept
{
    return allocator_ != nullptr;
}

VkResult R5VulkanMemoryAllocator::create_buffer(
    const VkBufferCreateInfo& create_info, R5VulkanMemoryUsage usage,
    const char* label, VkBuffer& buffer,
    R5VulkanAllocation& allocation) noexcept
{
    buffer = VK_NULL_HANDLE;
    allocation = {};
    if (!allocator_)
        return VK_ERROR_INITIALIZATION_FAILED;

    const VmaAllocationCreateInfo allocation_info =
        allocation_create_info(usage, true);
    VmaAllocation handle = nullptr;
    VmaAllocationInfo result_info = {};
    const VkResult result = vmaCreateBuffer(allocator_, &create_info,
        &allocation_info, &buffer, &handle, &result_info);
    if (result != VK_SUCCESS)
    {
        buffer = VK_NULL_HANDLE;
        return result;
    }
    if (label && *label)
        vmaSetAllocationName(allocator_, handle, label);
    allocation = describe_allocation(allocator_, handle, result_info);
    return VK_SUCCESS;
}

VkResult R5VulkanMemoryAllocator::create_image(
    const VkImageCreateInfo& create_info, R5VulkanMemoryUsage usage,
    const char* label, VkImage& image,
    R5VulkanAllocation& allocation) noexcept
{
    image = VK_NULL_HANDLE;
    allocation = {};
    if (!allocator_)
        return VK_ERROR_INITIALIZATION_FAILED;

    const VmaAllocationCreateInfo allocation_info =
        allocation_create_info(usage, true);
    VmaAllocation handle = nullptr;
    VmaAllocationInfo result_info = {};
    const VkResult result = vmaCreateImage(allocator_, &create_info,
        &allocation_info, &image, &handle, &result_info);
    if (result != VK_SUCCESS)
    {
        image = VK_NULL_HANDLE;
        return result;
    }
    if (label && *label)
        vmaSetAllocationName(allocator_, handle, label);
    allocation = describe_allocation(allocator_, handle, result_info);
    return VK_SUCCESS;
}

VkResult R5VulkanMemoryAllocator::allocate_for_buffer(VkBuffer buffer,
    R5VulkanMemoryUsage usage, const char* label,
    R5VulkanAllocation& allocation) noexcept
{
    allocation = {};
    if (!allocator_ || buffer == VK_NULL_HANDLE)
        return VK_ERROR_INITIALIZATION_FAILED;
    const VmaAllocationCreateInfo allocation_info =
        allocation_create_info(usage, false);
    VmaAllocation handle = nullptr;
    VmaAllocationInfo result_info = {};
    VkResult result = vmaAllocateMemoryForBuffer(allocator_, buffer,
        &allocation_info, &handle, &result_info);
    if (result == VK_SUCCESS)
        result = vmaBindBufferMemory(allocator_, handle, buffer);
    if (result != VK_SUCCESS)
    {
        if (handle)
            vmaFreeMemory(allocator_, handle);
        return result;
    }
    if (label && *label)
        vmaSetAllocationName(allocator_, handle, label);
    allocation = describe_allocation(allocator_, handle, result_info);
    return VK_SUCCESS;
}

VkResult R5VulkanMemoryAllocator::allocate_for_image(VkImage image,
    R5VulkanMemoryUsage usage, const char* label,
    R5VulkanAllocation& allocation) noexcept
{
    allocation = {};
    if (!allocator_ || image == VK_NULL_HANDLE)
        return VK_ERROR_INITIALIZATION_FAILED;
    const VmaAllocationCreateInfo allocation_info =
        allocation_create_info(usage, false);
    VmaAllocation handle = nullptr;
    VmaAllocationInfo result_info = {};
    VkResult result = vmaAllocateMemoryForImage(allocator_, image,
        &allocation_info, &handle, &result_info);
    if (result == VK_SUCCESS)
        result = vmaBindImageMemory(allocator_, handle, image);
    if (result != VK_SUCCESS)
    {
        if (handle)
            vmaFreeMemory(allocator_, handle);
        return result;
    }
    if (label && *label)
        vmaSetAllocationName(allocator_, handle, label);
    allocation = describe_allocation(allocator_, handle, result_info);
    return VK_SUCCESS;
}

VkResult R5VulkanMemoryAllocator::allocate(
    const VkMemoryRequirements& requirements, R5VulkanMemoryUsage usage,
    const char* label, R5VulkanAllocation& allocation) noexcept
{
    allocation = {};
    if (!allocator_)
        return VK_ERROR_INITIALIZATION_FAILED;
    const VmaAllocationCreateInfo allocation_info =
        allocation_create_info(usage, false);
    VmaAllocation handle = nullptr;
    VmaAllocationInfo result_info = {};
    const VkResult result = vmaAllocateMemory(allocator_, &requirements,
        &allocation_info, &handle, &result_info);
    if (result != VK_SUCCESS)
        return result;
    if (label && *label)
        vmaSetAllocationName(allocator_, handle, label);
    allocation = describe_allocation(allocator_, handle, result_info);
    return VK_SUCCESS;
}

VkResult R5VulkanMemoryAllocator::bind_buffer(
    const R5VulkanAllocation& allocation, VkDeviceSize offset,
    VkBuffer buffer) noexcept
{
    if (!allocator_ || !allocation || buffer == VK_NULL_HANDLE)
        return VK_ERROR_INITIALIZATION_FAILED;
    return vmaBindBufferMemory2(
        allocator_, allocation.handle, offset, buffer, nullptr);
}

VkResult R5VulkanMemoryAllocator::bind_image(
    const R5VulkanAllocation& allocation, VkDeviceSize offset,
    VkImage image) noexcept
{
    if (!allocator_ || !allocation || image == VK_NULL_HANDLE)
        return VK_ERROR_INITIALIZATION_FAILED;
    return vmaBindImageMemory2(
        allocator_, allocation.handle, offset, image, nullptr);
}

void R5VulkanMemoryAllocator::free(
    R5VulkanAllocation& allocation) noexcept
{
    if (allocator_ && allocation)
        vmaFreeMemory(allocator_, allocation.handle);
    allocation = {};
}

void R5VulkanMemoryAllocator::destroy_buffer(VkBuffer& buffer,
    R5VulkanAllocation& allocation) noexcept
{
    if (allocator_ && (buffer != VK_NULL_HANDLE || allocation))
        vmaDestroyBuffer(allocator_, buffer, allocation.handle);
    buffer = VK_NULL_HANDLE;
    allocation = {};
}

void R5VulkanMemoryAllocator::destroy_image(VkImage& image,
    R5VulkanAllocation& allocation) noexcept
{
    if (allocator_ && (image != VK_NULL_HANDLE || allocation))
        vmaDestroyImage(allocator_, image, allocation.handle);
    image = VK_NULL_HANDLE;
    allocation = {};
}

VkResult R5VulkanMemoryAllocator::flush(
    const R5VulkanAllocation& allocation, VkDeviceSize offset,
    VkDeviceSize size) noexcept
{
    if (!allocator_ || !allocation)
        return VK_ERROR_INITIALIZATION_FAILED;
    return vmaFlushAllocation(allocator_, allocation.handle, offset, size);
}

VkResult R5VulkanMemoryAllocator::invalidate(
    const R5VulkanAllocation& allocation, VkDeviceSize offset,
    VkDeviceSize size) noexcept
{
    if (!allocator_ || !allocation)
        return VK_ERROR_INITIALIZATION_FAILED;
    return vmaInvalidateAllocation(allocator_, allocation.handle, offset, size);
}

VkResult R5VulkanMemoryAllocator::map(
    R5VulkanAllocation& allocation, void** data) noexcept
{
    if (!allocator_ || !allocation || !data)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (allocation.mapped)
    {
        *data = allocation.mapped;
        return VK_SUCCESS;
    }
    const VkResult result =
        vmaMapMemory(allocator_, allocation.handle, data);
    if (result == VK_SUCCESS)
        allocation.mapped = *data;
    return result;
}

void R5VulkanMemoryAllocator::unmap(
    R5VulkanAllocation& allocation) noexcept
{
    // Upload and readback policies are persistently mapped. Their mapping
    // remains valid until the allocation is destroyed.
    (void)allocation;
}

std::array<R5VulkanHeapBudget, VK_MAX_MEMORY_HEAPS>
R5VulkanMemoryAllocator::heap_budgets() const noexcept
{
    std::array<R5VulkanHeapBudget, VK_MAX_MEMORY_HEAPS> result = {};
    if (!allocator_)
        return result;

    std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> budgets = {};
    vmaGetHeapBudgets(allocator_, budgets.data());
    for (std::size_t index = 0; index < result.size(); ++index)
    {
        result[index] = {
            .block_count = budgets[index].statistics.blockCount,
            .allocation_count = budgets[index].statistics.allocationCount,
            .block_bytes = budgets[index].statistics.blockBytes,
            .allocation_bytes = budgets[index].statistics.allocationBytes,
            .usage = budgets[index].usage,
            .budget = budgets[index].budget,
        };
    }
    return result;
}
} // namespace xray::render::r5
