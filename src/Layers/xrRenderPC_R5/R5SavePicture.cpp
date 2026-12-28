#ifdef XR_MODULES
#include <string.h>
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.r5.pure;
import xr.r5.pure3;
import xr.third.vulkan;
#endif
#ifndef XR_MODULES
#include "R5SavePicture.h"

#include <volk.h>

#include "R5DdsImage.h"
#include "R5VulkanCore.h"
#endif

#include <array>
#include <cstring>

namespace xray::render::r5
{
namespace
{
constexpr VkDeviceSize PictureBytes = VkDeviceSize{R5SavePicture::Size} * R5SavePicture::Size * 4;

void change_layout(VkCommandBuffer command, VkImage image, VkImageLayout old_layout, VkImageLayout new_layout,
    VkPipelineStageFlags old_stage, VkAccessFlags old_access, VkPipelineStageFlags new_stage,
    VkAccessFlags new_access)
{
    const VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = old_access,
        .dstAccessMask = new_access,
        .oldLayout = old_layout,
        .newLayout = new_layout,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    vkCmdPipelineBarrier(command, old_stage, new_stage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

bool is_bgra(VkFormat format)
{
    return format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB;
}

bool is_rgba(VkFormat format)
{
    return format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R8G8B8A8_SRGB;
}
} // namespace

bool R5SavePicture::create(VkPhysicalDevice physical_device, R5VulkanMemoryAllocator& allocator,
    VkFormat format) noexcept
{
    destroy(allocator);

    VkFormatProperties properties = {};
    vkGetPhysicalDeviceFormatProperties(physical_device, format, &properties);
    constexpr VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((!is_bgra(format) && !is_rgba(format)) || (properties.optimalTilingFeatures & needed) != needed)
        return false;

    const VkImageCreateInfo image_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = format,
        .extent = {Size, Size, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    const VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = PictureBytes,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    if (allocator.create_image(image_info, R5VulkanMemoryUsage::Device, "save picture", image_,
            image_memory_) != VK_SUCCESS ||
        allocator.create_buffer(buffer_info, R5VulkanMemoryUsage::Readback, "save picture readback", buffer_,
            buffer_memory_) != VK_SUCCESS)
    {
        destroy(allocator);
        return false;
    }
    format_ = format;
    return true;
}

void R5SavePicture::record_copy(VkPhysicalDevice physical_device,
    R5VulkanMemoryAllocator& allocator, VkCommandBuffer command, VkImage image, VkFormat format,
    VkExtent2D extent) noexcept
{
    if (format != format_)
    {
        // The GPU may still use the old image, or the CPU may wait for it.
        if (format == unusable_format_ || format_ != VK_FORMAT_UNDEFINED)
            return;
        if (!create(physical_device, allocator, format))
        {
            unusable_format_ = format;
            return;
        }
    }

    change_layout(command, image, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_ACCESS_TRANSFER_READ_BIT);
    change_layout(command, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_ACCESS_TRANSFER_WRITE_BIT);

    const VkImageBlit blit = {
        .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .srcOffsets = {{}, {static_cast<std::int32_t>(extent.width), static_cast<std::int32_t>(extent.height), 1}},
        .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .dstOffsets = {{}, {Size, Size, 1}},
    };
    vkCmdBlitImage(command, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image_,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

    change_layout(command, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_ACCESS_TRANSFER_READ_BIT);
    change_layout(command, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0);
    copied_ = true;
}

bool R5SavePicture::record_read(VkCommandBuffer command, std::uint32_t frame) noexcept
{
    if (!copied_ || reading_)
        return false;

    const VkBufferImageCopy copy = {
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {Size, Size, 1},
    };
    vkCmdCopyImageToBuffer(command, image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer_, 1, &copy);
    const VkBufferMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = buffer_,
        .size = VK_WHOLE_SIZE,
    };
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1,
        &barrier, 0, nullptr);
    reading_ = true;
    finished_ = false;
    frame_ = frame;
    return true;
}

bool R5SavePicture::take(R5VulkanMemoryAllocator& allocator, ScreenshotImage& picture) noexcept
{
    picture = {};
    if (!finished_)
        return false;
    reading_ = finished_ = false;

    void* mapped = nullptr;
    if (allocator.map(buffer_memory_, &mapped) != VK_SUCCESS || !mapped)
        return true;
    if (allocator.invalidate(buffer_memory_) == VK_SUCCESS)
    {
        try
        {
            picture.pixels.resize(PictureBytes);
            std::memcpy(picture.pixels.data(), mapped, PictureBytes);
            picture.extent = {Size, Size};
            picture.format = is_bgra(format_) ? ScreenshotPixelFormat::Bgra8 : ScreenshotPixelFormat::Rgba8;
        }
        catch (...)
        {
            picture = {};
        }
    }
    allocator.unmap(buffer_memory_);
    return true;
}

void R5SavePicture::destroy(R5VulkanMemoryAllocator& allocator) noexcept
{
    allocator.destroy_image(image_, image_memory_);
    allocator.destroy_buffer(buffer_, buffer_memory_);
    format_ = VK_FORMAT_UNDEFINED;
    copied_ = reading_ = finished_ = false;
}

std::vector<std::byte> make_save_picture_file(const ScreenshotImage& picture)
{
    constexpr std::uint32_t file_size = 128;
    constexpr std::uint32_t step = R5SavePicture::Size / file_size;
    if (picture.pixels.size() != PictureBytes)
        return {};

    const bool bgra = picture.format == ScreenshotPixelFormat::Bgra8;
    std::vector<std::byte> pixels;
    pixels.reserve(std::size_t{file_size} * file_size * 4);
    for (std::uint32_t y = 0; y != file_size; ++y)
    {
        for (std::uint32_t x = 0; x != file_size; ++x)
        {
            std::array<std::uint32_t, 3> sum = {};
            for (std::uint32_t row = 0; row != step; ++row)
            {
                const std::uint8_t* source =
                    picture.pixels.data() + (std::size_t{y * step + row} * R5SavePicture::Size + x * step) * 4;
                for (std::uint32_t column = 0; column != step; ++column, source += 4)
                    for (std::size_t channel = 0; channel != sum.size(); ++channel)
                        sum[channel] += source[channel];
            }
            for (std::size_t channel = 0; channel != sum.size(); ++channel)
            {
                const std::uint32_t value = sum[bgra ? channel : 2 - channel];
                pixels.push_back(static_cast<std::byte>((value + step * step / 2) / (step * step)));
            }
            pixels.push_back(std::byte{255});
        }
    }
    return make_bgra_dds(pixels, file_size, file_size);
}
} // namespace xray::render::r5
