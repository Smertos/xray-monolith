#ifdef XR_MODULES
#include <stdio.h>
#include <string.h>
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.r5.pure2;
#endif
#ifndef XR_MODULES
#include "R5PipelineCacheFile.h"

#include "R5ShaderCache.h"
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace xray::render::r5
{
namespace
{
struct PipelineCacheFileHeader
{
    std::uint32_t magic = 0x43505235u; // "5RPC"
    std::uint32_t schema = 1;
    std::uint32_t driver_version = 0;
    std::uint32_t pointer_size = sizeof(void*);
    std::uint64_t data_size = 0;
    std::uint64_t data_hash = 0;

    bool operator==(const PipelineCacheFileHeader&) const = default;
};
static_assert(std::has_unique_object_representations_v<PipelineCacheFileHeader>);

PipelineCacheFileHeader pipeline_cache_file_header(
    const VkPhysicalDeviceProperties& device, std::span<const std::byte> data) noexcept
{
    return {.driver_version = device.driverVersion, .data_size = data.size(),
        .data_hash = r5_cache_hash(data)};
}
}

std::string pipeline_cache_file_identity(const VkPhysicalDeviceProperties& device)
{
    char identity[48];
    std::snprintf(identity, sizeof(identity), "vulkan_pipelines_%08x_%08x",
        device.vendorID, device.deviceID);
    return identity;
}

std::vector<std::byte> encode_pipeline_cache_file(
    const VkPhysicalDeviceProperties& device, std::span<const std::byte> data)
{
    const PipelineCacheFileHeader header = pipeline_cache_file_header(device, data);
    const auto header_bytes = std::as_bytes(std::span(&header, 1));
    std::vector<std::byte> file(header_bytes.begin(), header_bytes.end());
    file.insert(file.end(), data.begin(), data.end());
    return file;
}

std::span<const std::byte> decode_pipeline_cache_file(
    const VkPhysicalDeviceProperties& device, std::span<const std::byte> file) noexcept
{
    PipelineCacheFileHeader stored;
    VkPipelineCacheHeaderVersionOne vulkan;
    if (file.size() < sizeof(stored) + sizeof(vulkan))
        return {};
    std::memcpy(&stored, file.data(), sizeof(stored));
    const std::span<const std::byte> data = file.subspan(sizeof(stored));
    if (stored != pipeline_cache_file_header(device, data))
        return {};
    std::memcpy(&vulkan, data.data(), sizeof(vulkan));
    if (vulkan.headerSize < sizeof(vulkan) || vulkan.headerSize > data.size() ||
        vulkan.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE ||
        vulkan.vendorID != device.vendorID || vulkan.deviceID != device.deviceID ||
        std::memcmp(vulkan.pipelineCacheUUID, device.pipelineCacheUUID, VK_UUID_SIZE) != 0)
    {
        return {};
    }
    return data;
}
}
