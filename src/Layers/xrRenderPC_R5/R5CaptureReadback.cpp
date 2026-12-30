#include "R5CaptureReadback.h"

#include <volk.h>

#include <cstring>

namespace xray::render::r5
{
namespace
{
VkBufferMemoryBarrier2 host_barrier(VkBuffer buffer) noexcept
{
    return {
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT,
        .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = buffer,
        .size = VK_WHOLE_SIZE,
    };
}
} // namespace

std::size_t r5_capture_pixel_size(VkFormat format) noexcept
{
    switch (format)
    {
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_R16G16_SFLOAT:
    case VK_FORMAT_D32_SFLOAT:
        return 4;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
    case VK_FORMAT_R32G32_UINT:
        return 8;
    default:
        return 0;
    }
}

R5CaptureReadback::Copy* R5CaptureReadback::add(
    R5VulkanMemoryAllocator& allocator, CapturedImage description) noexcept
{
    const VkExtent2D extent = description.extent;
    const VkDeviceSize size = VkDeviceSize{extent.width} * extent.height *
        r5_capture_pixel_size(description.format);
    if (size == 0)
        return nullptr;
    try
    {
        copies_.push_back({std::move(description)});
    }
    catch (...)
    {
        return nullptr;
    }
    Copy& copy = copies_.back();
    const VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    if (allocator.create_buffer(buffer_info, R5VulkanMemoryUsage::Readback, "frame capture", copy.buffer,
            copy.memory) != VK_SUCCESS)
    {
        copies_.pop_back();
        return nullptr;
    }
    return &copy;
}

bool R5CaptureReadback::record(VkCommandBuffer command, R5VulkanMemoryAllocator& allocator, VkImage image,
    VkImageLayout layout, CapturedImage description) noexcept
{
    const VkExtent2D extent = description.extent;
    const VkImageAspectFlags aspect = description.format == VK_FORMAT_D32_SFLOAT ?
        VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    const Copy* const copy = add(allocator, std::move(description));
    if (!copy)
        return false;

    VkImageMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
        .oldLayout = layout,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {aspect, 0, 1, 0, 1},
    };
    VkDependencyInfo dependency = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier,
    };
    vkCmdPipelineBarrier2(command, &dependency);
    const VkBufferImageCopy region = {
        .imageSubresource = {aspect, 0, 0, 1},
        .imageExtent = {extent.width, extent.height, 1},
    };
    vkCmdCopyImageToBuffer(command, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, copy->buffer, 1, &region);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_NONE;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout = layout;
    const VkBufferMemoryBarrier2 to_host = host_barrier(copy->buffer);
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = &to_host;
    vkCmdPipelineBarrier2(command, &dependency);
    return true;
}

bool R5CaptureReadback::record(VkCommandBuffer command, R5VulkanMemoryAllocator& allocator,
    VkBuffer buffer, CapturedImage description) noexcept
{
    const VkBufferCopy region = {.size = VkDeviceSize{description.extent.width} *
        description.extent.height * r5_capture_pixel_size(description.format)};
    const Copy* const copy = add(allocator, std::move(description));
    if (!copy)
        return false;
    VkMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
    };
    VkDependencyInfo dependency = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .memoryBarrierCount = 1,
        .pMemoryBarriers = &barrier,
    };
    vkCmdPipelineBarrier2(command, &dependency);
    vkCmdCopyBuffer(command, buffer, copy->buffer, 1, &region);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_NONE;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_NONE;
    const VkBufferMemoryBarrier2 to_host = host_barrier(copy->buffer);
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = &to_host;
    vkCmdPipelineBarrier2(command, &dependency);
    return true;
}

std::vector<CapturedImage> R5CaptureReadback::take(R5VulkanMemoryAllocator& allocator) noexcept
{
    std::vector<CapturedImage> images;
    try
    {
        images.reserve(copies_.size());
        for (Copy& copy : copies_)
        {
            const VkExtent2D extent = copy.image.extent;
            const std::size_t size = std::size_t{extent.width} * extent.height *
                r5_capture_pixel_size(copy.image.format);
            void* mapped = nullptr;
            if (allocator.map(copy.memory, &mapped) != VK_SUCCESS || !mapped)
                continue;
            if (allocator.invalidate(copy.memory) == VK_SUCCESS)
            {
                const auto* bytes = static_cast<const std::byte*>(mapped);
                try
                {
                    copy.image.bytes.assign(bytes, bytes + size);
                    images.push_back(std::move(copy.image));
                }
                catch (...)
                {
                    // Without memory for this image, the next one can still fit.
                }
            }
            allocator.unmap(copy.memory);
            allocator.destroy_buffer(copy.buffer, copy.memory);
        }
    }
    catch (...)
    {
    }
    destroy(allocator);
    return images;
}

void R5CaptureReadback::destroy(R5VulkanMemoryAllocator& allocator) noexcept
{
    for (Copy& copy : copies_)
        allocator.destroy_buffer(copy.buffer, copy.memory);
    copies_.clear();
}
} // namespace xray::render::r5
