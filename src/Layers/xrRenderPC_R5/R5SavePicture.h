#pragma once

#include "R5VulkanMemory.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace xray::render::r5
{
struct ScreenshotImage;

// What a frame shows, for the choice of the frames that may become the picture.
struct R5FrameContents
{
    bool game = false;
    // Its windows for saving and loading draw over the game, in a frame of the
    // gameplay graph. Only its first page has a frame of its own.
    bool main_menu = false;
    bool console = false;
    bool loading = false;

    bool only_the_game() const noexcept { return game && !main_menu && !console && !loading; }
};

// Keeps a small copy of a recent frame of the game on the GPU. A game that is
// saved from the menu needs a picture without the menu, and drawing a frame for
// it would take two changes of the render graph. Nothing here waits for the GPU.
class R5SavePicture final
{
public:
    static constexpr std::uint32_t Size = 512;

    // Records the copy of a swapchain image, which is ready to be presented.
    void record_copy(VkPhysicalDevice physical_device, R5VulkanMemoryAllocator& allocator,
        VkCommandBuffer command, VkImage image, VkFormat format, VkExtent2D extent) noexcept;
    // Records the way of the last copy to the CPU. Returns false without a copy.
    bool record_read(VkCommandBuffer command, std::uint32_t frame) noexcept;
    // The GPU has finished a frame.
    void frame_finished(std::uint32_t frame) noexcept { finished_ = finished_ || (reading_ && frame == frame_); }

    bool reading() const noexcept { return reading_; }
    std::uint32_t frame() const noexcept { return frame_; }
    // The next game is another one.
    void forget() noexcept { copied_ = false; }
    // Returns false if there is nothing to take yet.
    bool take(R5VulkanMemoryAllocator& allocator, ScreenshotImage& picture) noexcept;
    void destroy(R5VulkanMemoryAllocator& allocator) noexcept;

private:
    bool create(VkPhysicalDevice physical_device, R5VulkanMemoryAllocator& allocator,
        VkFormat format) noexcept;

    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkFormat unusable_format_ = VK_FORMAT_UNDEFINED;
    VkImage image_ = VK_NULL_HANDLE;
    R5VulkanAllocation image_memory_;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation buffer_memory_;
    bool copied_ = false;
    bool reading_ = false;
    bool finished_ = false;
    std::uint32_t frame_ = 0;
};

// The file that the load dialog shows, in the size that R4 writes. The picture is
// Size pixels wide and high.
std::vector<std::byte> make_save_picture_file(const ScreenshotImage& picture);
} // namespace xray::render::r5
