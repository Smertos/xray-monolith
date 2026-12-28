#ifdef XR_MODULES
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.r5.pure;
import xr.third.vulkan;
#endif
#ifndef XR_MODULES
#include <volk.h>

#include "R5FrameResources.h"
#endif

#include <utility>

namespace xray::render::r5
{
namespace
{
const std::vector<VkImage> EmptyImages;
const std::vector<VkImageView> EmptyViews;
} // namespace

R5FrameResources::R5FrameResources(VkDevice device,
    R5VulkanMemoryAllocator* memory_allocator, VkExtent2D extent,
    std::size_t image_count)
    : device_(device), memory_allocator_(memory_allocator), extent_(extent),
      image_count_(image_count)
{
}

R5FrameResources::~R5FrameResources()
{
    reset();
}

R5FrameResources::R5FrameResources(R5FrameResources&& other) noexcept
{
    move_from(std::move(other));
}

R5FrameResources& R5FrameResources::operator=(R5FrameResources&& other) noexcept
{
    if (this != &other)
    {
        reset();
        move_from(std::move(other));
    }
    return *this;
}

std::size_t R5FrameResources::index(R5FrameResource semantic) noexcept
{
    return static_cast<std::size_t>(semantic);
}

bool R5FrameResources::adopt_external(R5FrameResource semantic, VkFormat format,
                                      std::vector<VkImage> images, std::vector<VkImageView> views)
{
    return adopt(semantic, format, std::move(images), {}, std::move(views), false);
}

bool R5FrameResources::adopt_owned(R5FrameResource semantic, VkFormat format,
                                   std::vector<VkImage> images,
                                   std::vector<R5VulkanAllocation> memories,
                                   std::vector<VkImageView> views)
{
    return adopt(semantic, format, std::move(images), std::move(memories), std::move(views), true);
}

bool R5FrameResources::adopt(R5FrameResource semantic, VkFormat format, std::vector<VkImage> images,
                             std::vector<R5VulkanAllocation> memories, std::vector<VkImageView> views,
                             bool owns_images)
{
    const std::size_t plane_index = index(semantic);
    if (plane_index >= planes_.size() || planes_[plane_index].present ||
        format == VK_FORMAT_UNDEFINED || images.size() != image_count_ ||
        views.size() != image_count_ || (owns_images && memories.size() != image_count_) ||
        (!owns_images && !memories.empty()))
    {
        return false;
    }

    Plane& plane = planes_[plane_index];
    plane.format = format;
    plane.images = std::move(images);
    plane.memories = std::move(memories);
    plane.views = std::move(views);
    plane.owns_images = owns_images;
    plane.present = true;
    return true;
}

bool R5FrameResources::complete_for(const R5FrameRecipe& recipe, std::string& diagnostics) const
{
    diagnostics.clear();
    if (extent_.width == 0 || extent_.height == 0 || image_count_ == 0)
    {
        diagnostics = "Frame-resource candidate has an empty extent or image count";
        return false;
    }
    std::array<bool, ResourceCount> required = {};
    for (const R5FramePass& pass : recipe.passes)
    {
        for (const R5FrameResourceUse& use : pass.uses)
        {
            const std::size_t plane_index = index(use.resource);
            if (plane_index < required.size())
                required[plane_index] = true;
        }
    }
    for (std::size_t plane_index = 0; plane_index != required.size(); ++plane_index)
    {
        if (!required[plane_index])
            continue;
        const Plane& plane = planes_[plane_index];
        if (!plane.present || plane.images.size() != image_count_ ||
            plane.views.size() != image_count_ ||
            (plane.owns_images && plane.memories.size() != image_count_))
        {
            diagnostics = "Frame-resource candidate is missing ";
            diagnostics += r5_frame_resource_name(static_cast<R5FrameResource>(plane_index));
            return false;
        }
    }
    return true;
}

void R5FrameResources::reset() noexcept
{
    for (Plane& plane : planes_)
    {
        if (device_ != VK_NULL_HANDLE)
        {
            for (VkImageView view : plane.views)
            {
                if (view != VK_NULL_HANDLE)
                    vkDestroyImageView(device_, view, nullptr);
            }
            if (plane.owns_images)
            {
                for (std::size_t index = 0; index < plane.images.size(); ++index)
                {
                    if (memory_allocator_)
                        memory_allocator_->destroy_image(
                            plane.images[index], plane.memories[index]);
                }
            }
        }
        plane = {};
    }
    device_ = VK_NULL_HANDLE;
    memory_allocator_ = nullptr;
    extent_ = {};
    image_count_ = 0;
}

VkExtent2D R5FrameResources::extent() const noexcept
{
    return extent_;
}

std::size_t R5FrameResources::image_count() const noexcept
{
    return image_count_;
}

VkFormat R5FrameResources::format(R5FrameResource semantic) const noexcept
{
    const std::size_t plane_index = index(semantic);
    return plane_index < planes_.size() ? planes_[plane_index].format : VK_FORMAT_UNDEFINED;
}

const std::vector<VkImage>& R5FrameResources::images(R5FrameResource semantic) const noexcept
{
    const std::size_t plane_index = index(semantic);
    return plane_index < planes_.size() ? planes_[plane_index].images : EmptyImages;
}

const std::vector<VkImageView>& R5FrameResources::views(R5FrameResource semantic) const noexcept
{
    const std::size_t plane_index = index(semantic);
    return plane_index < planes_.size() ? planes_[plane_index].views : EmptyViews;
}

void R5FrameResources::move_from(R5FrameResources&& other) noexcept
{
    device_ = std::exchange(other.device_, VK_NULL_HANDLE);
    memory_allocator_ = std::exchange(other.memory_allocator_, nullptr);
    extent_ = std::exchange(other.extent_, {});
    image_count_ = std::exchange(other.image_count_, 0);
    planes_ = std::move(other.planes_);
    other.planes_ = {};
}

bool publish_r5_frame_resources(R5FrameResources& active, R5FrameResources&& candidate,
                                const R5FrameRecipe& recipe, std::string& diagnostics)
{
    if (!candidate.complete_for(recipe, diagnostics))
        return false;
    active = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
