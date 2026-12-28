#pragma once

#include "R5VulkanMemory.h"

#ifndef XR_MODULES
#include <vulkan/vulkan.h>
#endif

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
inline constexpr std::uint64_t R5CanonicalGeometryArenaChunkSize =
    64ULL * 1024ULL * 1024ULL;

struct R5CanonicalGeometryArenaRange
{
    std::uint32_t chunk = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;

    bool operator==(const R5CanonicalGeometryArenaRange&) const = default;
};

struct R5CanonicalGeometryArenaReservation
{
    R5CanonicalGeometryArenaRange vertices;
    R5CanonicalGeometryArenaRange indices;

    bool operator==(const R5CanonicalGeometryArenaReservation&) const = default;
};

struct R5CanonicalGeometryArenaChunk
{
    std::uint64_t size = 0;
    bool dedicated = false;

    bool operator==(const R5CanonicalGeometryArenaChunk&) const = default;
};

struct R5CanonicalGeometryArenaStatistics
{
    std::uint64_t allocated_bytes = 0;
    std::uint64_t used_bytes = 0;
    std::uint32_t chunk_count = 0;
    std::uint32_t oversize_chunk_count = 0;

    bool operator==(const R5CanonicalGeometryArenaStatistics&) const = default;
};

class R5CanonicalGeometryArenaLayout
{
public:
    explicit R5CanonicalGeometryArenaLayout(
        std::uint64_t chunk_size = R5CanonicalGeometryArenaChunkSize) noexcept;

    // index_bytes may be 0 for a mesh that uses the indices of another one.
    bool reserve(std::uint64_t vertex_bytes, std::uint64_t index_bytes,
        R5CanonicalGeometryArenaReservation& reservation) noexcept;
    // Counts one more user of the ranges in a chunk.
    void retain_chunk(std::uint32_t chunk) noexcept;
    // Drops one range. Returns true when it was the last range of its chunk:
    // the chunk is then empty (size 0) and its index is free for a new chunk.
    bool release_range(std::uint32_t chunk) noexcept;
    std::span<const R5CanonicalGeometryArenaChunk> chunks() const noexcept;
    R5CanonicalGeometryArenaStatistics statistics() const noexcept;

private:
    bool reserve_range(std::uint64_t size, std::uint64_t alignment,
        R5CanonicalGeometryArenaRange& range);
    bool append_chunk(std::uint64_t size, bool dedicated,
        std::uint32_t& index);

    std::uint64_t chunk_size_ = R5CanonicalGeometryArenaChunkSize;
    std::vector<R5CanonicalGeometryArenaChunk> chunks_;
    std::vector<std::uint64_t> used_;
    std::vector<std::uint32_t> live_ranges_;
    std::optional<std::uint32_t> active_regular_chunk_;
};

struct R5CanonicalGeometryArenaAddresses
{
    VkDeviceAddress vertices = 0;
    VkDeviceAddress indices = 0;

    bool operator==(const R5CanonicalGeometryArenaAddresses&) const = default;
};

struct R5CanonicalGeometryArenaRuntimeStatistics
{
    R5CanonicalGeometryArenaStatistics device;
    std::uint64_t staging_allocated_bytes = 0;
    std::uint64_t pending_bytes = 0;
    std::uint64_t uploaded_bytes = 0;
};

class R5CanonicalGeometryArena
{
public:
    explicit R5CanonicalGeometryArena(
        std::uint64_t chunk_size = R5CanonicalGeometryArenaChunkSize) noexcept;
    ~R5CanonicalGeometryArena();

    R5CanonicalGeometryArena(const R5CanonicalGeometryArena&) = delete;
    R5CanonicalGeometryArena& operator=(const R5CanonicalGeometryArena&) = delete;

    bool initialize(VkDevice device, R5VulkanMemoryAllocator& allocator,
        std::uint32_t frame_count) noexcept;
    void shutdown() noexcept;
    // With shared_indices, an address inside the range of another mesh, there are
    // no indices to upload. release() is the same for both.
    bool stage(std::span<const std::byte> vertices,
        std::span<const std::byte> indices,
        R5CanonicalGeometryArenaAddresses& addresses,
        std::string& diagnostics, VkDeviceAddress shared_indices = 0) noexcept;
    // Forgets the uploads of a mesh that no frame has recorded yet. Without this,
    // a later frame could still write to the ranges when release() frees them.
    // An address of 0 keeps an upload that another mesh needs.
    void cancel_pending(const R5CanonicalGeometryArenaAddresses& addresses) noexcept;
    // Gives back the ranges of a mesh and frees every chunk left without a mesh.
    // The GPU must have finished all work that can read these addresses.
    // Returns the number of device bytes freed.
    std::uint64_t release(const R5CanonicalGeometryArenaAddresses& addresses) noexcept;
    void begin_frame(std::uint32_t frame_index) noexcept;
    bool record_pending(VkCommandBuffer command, std::uint32_t frame_index,
        std::string& diagnostics) noexcept;
    R5CanonicalGeometryArenaRuntimeStatistics statistics() const noexcept;

private:
    struct DeviceChunk
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        R5VulkanAllocation memory;
        VkDeviceAddress address = 0;
        VkDeviceSize size = 0;
    };
    struct StagingChunk
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        R5VulkanAllocation memory;
        VkDeviceSize size = 0;
        VkDeviceSize used = 0;
        bool dedicated = false;
    };
    struct PendingCopy
    {
        std::uint32_t staging_chunk = 0;
        std::uint32_t device_chunk = 0;
        VkDeviceSize source_offset = 0;
        VkDeviceSize destination_offset = 0;
        VkDeviceSize size = 0;
    };

    bool ensure_device_chunks(std::string& diagnostics);
    std::uint64_t release_range(std::uint32_t chunk) noexcept;
    // The number of chunks when the address is in none of them.
    std::uint32_t chunk_of(VkDeviceAddress address) const noexcept;
    bool stage_range(std::span<const std::byte> bytes,
        const R5CanonicalGeometryArenaRange& destination,
        std::string& diagnostics);
    bool append_staging_chunk(VkDeviceSize size, bool dedicated,
        std::uint32_t& index, std::string& diagnostics);
    void destroy_staging_chunk(StagingChunk& chunk) noexcept;

    std::uint64_t chunk_size_ = R5CanonicalGeometryArenaChunkSize;
    VkDevice device_ = VK_NULL_HANDLE;
    R5VulkanMemoryAllocator* allocator_ = nullptr;
    R5CanonicalGeometryArenaLayout layout_;
    std::vector<DeviceChunk> device_chunks_;
    std::vector<StagingChunk> pending_staging_;
    std::vector<PendingCopy> pending_copies_;
    std::vector<std::vector<StagingChunk>> retired_staging_;
    std::uint64_t uploaded_bytes_ = 0;
};
} // namespace xray::render::r5
