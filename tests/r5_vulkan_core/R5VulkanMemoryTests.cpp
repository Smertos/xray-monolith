#include "R5VulkanMemory.h"

#include <cstdlib>
#include <iostream>

namespace r5_vulkan_memory_tests
{
using namespace xray::render::r5;

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void EmptyAllocatorRejectsResourceCreation()
{
    R5VulkanMemoryAllocator allocator;
    Require(!allocator.valid(), "default allocator must be empty");

    VkBuffer buffer = VK_NULL_HANDLE;
    R5VulkanAllocation allocation;
    const VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = 4096,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    const VkResult result = allocator.create_buffer(buffer_info,
        R5VulkanMemoryUsage::Device, "uninitialized", buffer, allocation);

    Require(result == VK_ERROR_INITIALIZATION_FAILED,
        "empty allocator accepted buffer creation");
    Require(buffer == VK_NULL_HANDLE && !allocation,
        "failed creation returned owned handles");
}

void EmptyAllocatorCleanupIsIdempotent()
{
    R5VulkanMemoryAllocator allocator;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    R5VulkanAllocation buffer_allocation;
    R5VulkanAllocation image_allocation;

    allocator.destroy_buffer(buffer, buffer_allocation);
    allocator.destroy_image(image, image_allocation);
    allocator.shutdown();
    allocator.shutdown();

    Require(buffer == VK_NULL_HANDLE && !buffer_allocation,
        "empty buffer cleanup created ownership");
    Require(image == VK_NULL_HANDLE && !image_allocation,
        "empty image cleanup created ownership");
    Require(!allocator.valid(), "empty shutdown produced an allocator");

    for (const R5VulkanHeapBudget& budget : allocator.heap_budgets())
    {
        Require(budget.block_count == 0 && budget.allocation_count == 0 &&
                budget.block_bytes == 0 && budget.allocation_bytes == 0 &&
                budget.usage == 0 && budget.budget == 0,
            "empty allocator reported a heap budget");
    }
}
} // namespace r5_vulkan_memory_tests

int R5VulkanMemoryTests(int, char**)
{
    using namespace r5_vulkan_memory_tests;

    EmptyAllocatorRejectsResourceCreation();
    EmptyAllocatorCleanupIsIdempotent();
    return EXIT_SUCCESS;
}
