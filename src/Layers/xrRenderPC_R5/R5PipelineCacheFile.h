#pragma once

#ifndef XR_MODULES
#include <vulkan/vulkan.h>
#endif

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
// Each device has its own file, so changing the GPU keeps both.
std::string pipeline_cache_file_identity(const VkPhysicalDeviceProperties& device);

// The stored VkPipelineCache data. Drivers may crash on data that they did not
// write, so decoding returns nothing unless the file is intact and comes from
// the same device, driver version, and pipeline cache UUID.
std::vector<std::byte> encode_pipeline_cache_file(
    const VkPhysicalDeviceProperties& device, std::span<const std::byte> data);
std::span<const std::byte> decode_pipeline_cache_file(
    const VkPhysicalDeviceProperties& device, std::span<const std::byte> file) noexcept;
}
