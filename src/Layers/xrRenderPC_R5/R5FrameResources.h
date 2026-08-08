#pragma once

#include "R5FrameRecipe.h"
#include "R5VulkanMemory.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace xray::render::r5
{
class R5FrameResources final
{
  public:
    R5FrameResources() = default;
    R5FrameResources(VkDevice device, R5VulkanMemoryAllocator* memory_allocator,
        VkExtent2D extent, std::size_t image_count);
    ~R5FrameResources();

    R5FrameResources(const R5FrameResources&) = delete;
    R5FrameResources& operator=(const R5FrameResources&) = delete;
    R5FrameResources(R5FrameResources&& other) noexcept;
    R5FrameResources& operator=(R5FrameResources&& other) noexcept;

    bool adopt_external(R5FrameResource semantic, VkFormat format, std::vector<VkImage> images,
                        std::vector<VkImageView> views);
    bool adopt_owned(R5FrameResource semantic, VkFormat format, std::vector<VkImage> images,
                     std::vector<R5VulkanAllocation> memories, std::vector<VkImageView> views);

    bool complete_for(const R5FrameRecipe& recipe, std::string& diagnostics) const;
    void reset() noexcept;

    VkExtent2D extent() const noexcept;
    std::size_t image_count() const noexcept;
    VkFormat format(R5FrameResource semantic) const noexcept;
    const std::vector<VkImage>& images(R5FrameResource semantic) const noexcept;
    const std::vector<VkImageView>& views(R5FrameResource semantic) const noexcept;

  private:
    struct Plane
    {
        VkFormat format = VK_FORMAT_UNDEFINED;
        std::vector<VkImage> images;
        std::vector<R5VulkanAllocation> memories;
        std::vector<VkImageView> views;
        bool owns_images = false;
        bool present = false;
    };

    static constexpr std::size_t ResourceCount = static_cast<std::size_t>(R5FrameResource::Count);
    static std::size_t index(R5FrameResource semantic) noexcept;
    bool adopt(R5FrameResource semantic, VkFormat format, std::vector<VkImage> images,
               std::vector<R5VulkanAllocation> memories, std::vector<VkImageView> views,
               bool owns_images);
    void move_from(R5FrameResources&& other) noexcept;

    VkDevice device_ = VK_NULL_HANDLE;
    R5VulkanMemoryAllocator* memory_allocator_ = nullptr;
    VkExtent2D extent_ = {};
    std::size_t image_count_ = 0;
    std::array<Plane, ResourceCount> planes_;
};

bool publish_r5_frame_resources(R5FrameResources& active, R5FrameResources&& candidate,
                                const R5FrameRecipe& recipe, std::string& diagnostics);
} // namespace xray::render::r5
