#pragma once

#include "R5VulkanMemory.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace xray::render::r5
{
// Tightly packed rows, top to bottom, in the format of the image.
struct CapturedImage
{
    std::string source; // Its name in the render graph, or "final".
    std::string node;   // The node after which it was copied.
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent = {};
    std::vector<std::byte> bytes;
};

// The states of the shadow maps, R5ShadowViewState in the shaders. A capture has them as
// an image of one row, whose pixels are the pairs of outdated and needed.
inline constexpr const char* R5CapturedShadowViews = "gameplay_shadow_views.shadowViews";
// What the frame reads of the three shadow maps of the sun, in the same way.
struct R5GpuSunViewState
{
    // Minimum x and y, minus the maximum x and y in clip space, and minus the largest depth.
    std::array<std::int32_t, 5> limits;
    std::uint32_t sees_sky;
    // In a frame without the casters of the sun, instead of the value before.
    std::uint32_t wanted;
    std::uint32_t padding;
};
using R5GpuSunViews = std::array<R5GpuSunViewState, 3>;
inline constexpr float R5SunViewScale = 16777216.f;
inline constexpr const char* R5CapturedSunViews = "gameplay_sun_views_begin.sunViews";

// Zero for a format that a capture cannot read.
std::size_t r5_capture_pixel_size(VkFormat format) noexcept;

// Copies images of a frame to the CPU. Each copy has a buffer of its own, which
// exists only until the images are taken.
class R5CaptureReadback final
{
public:
    // Records a copy. The image comes back in its layout, and commands before and
    // after wait for each other. Returns false, without a command, if the format
    // or the memory does not allow a copy.
    bool record(VkCommandBuffer command, R5VulkanMemoryAllocator& allocator, VkImage image,
        VkImageLayout layout, CapturedImage description) noexcept;
    // The same for a buffer that holds the pixels.
    bool record(VkCommandBuffer command, R5VulkanMemoryAllocator& allocator, VkBuffer buffer,
        CapturedImage description) noexcept;
    bool empty() const noexcept { return copies_.empty(); }
    // The GPU must have finished the commands. Leaves out what cannot be read.
    std::vector<CapturedImage> take(R5VulkanMemoryAllocator& allocator) noexcept;
    void destroy(R5VulkanMemoryAllocator& allocator) noexcept;

private:
    struct Copy
    {
        CapturedImage image;
        VkBuffer buffer = VK_NULL_HANDLE;
        R5VulkanAllocation memory;
    };
    Copy* add(R5VulkanMemoryAllocator& allocator, CapturedImage description) noexcept;

    std::vector<Copy> copies_;
};
} // namespace xray::render::r5
