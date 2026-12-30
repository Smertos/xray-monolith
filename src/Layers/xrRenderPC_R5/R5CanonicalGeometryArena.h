#pragma once

#include "R5VulkanMemory.h"

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <map>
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

    bool reserve(std::uint64_t size, R5CanonicalGeometryArenaRange& range) noexcept;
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

// Which part of the one index buffer belongs to which mesh.
class R5IndexRanges
{
public:
    // The first index of a new range. It lies behind the others while the capacity
    // allows it, then in the first gap, and only then beyond the capacity.
    std::optional<std::uint32_t> reserve(std::uint32_t count, std::uint32_t capacity);
    // Counts one more user of the range around an index.
    bool retain(std::uint32_t index) noexcept;
    // Drops one user. Returns true when it was the last one: the range is then free.
    bool release(std::uint32_t index) noexcept;
    bool contains(std::uint32_t index) noexcept { return around(index) != ranges_.end(); }
    // Behind the last range.
    std::uint32_t end() const noexcept;
    std::uint64_t used() const noexcept { return used_; }

private:
    struct Range
    {
        std::uint32_t count = 0;
        std::uint32_t users = 0;
    };
    using Ranges = std::map<std::uint32_t, Range>;
    Ranges::iterator around(std::uint32_t index) noexcept;

    Ranges ranges_;
    std::uint64_t used_ = 0;
};

inline constexpr std::uint32_t R5NoIndices = 0xffffffffU;

struct R5CanonicalGeometryArenaAddresses
{
    VkDeviceAddress vertices = 0;
    // In the index buffer.
    std::uint32_t first_index = R5NoIndices;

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
    // With shared_indices, an index inside the range of another mesh, there are no
    // indices to upload. release() is the same for both.
    bool stage(std::span<const std::byte> vertices,
        std::span<const std::uint16_t> indices,
        R5CanonicalGeometryArenaAddresses& addresses,
        std::string& diagnostics, std::uint32_t shared_indices = R5NoIndices) noexcept;
    // For a mesh that uses the vertices of another one. Its address of vertices is then 0
    // for release() and cancel_pending().
    bool stage_indices(std::span<const std::uint16_t> indices, std::uint32_t& first_index,
        std::string& diagnostics) noexcept;
    // Forgets the uploads of a mesh that no frame has recorded yet. Without this,
    // a later frame could still write to the ranges when release() frees them.
    // Without indices in the addresses, those stay because another mesh needs them.
    void cancel_pending(const R5CanonicalGeometryArenaAddresses& addresses) noexcept;
    // Gives back the ranges of a mesh and frees every chunk left without a mesh.
    // The GPU must have finished all work that can read these addresses.
    // Returns the number of device bytes freed.
    std::uint64_t release(const R5CanonicalGeometryArenaAddresses& addresses) noexcept;
    void begin_frame(std::uint32_t frame_index) noexcept;
    // Makes room for indices that belong to one frame. Its previous ones are gone.
    bool reserve_frame_indices(std::uint32_t frame_index, std::uint32_t count,
        std::uint32_t& first_index, std::string& diagnostics) noexcept;
    // Also copies the indices of the frame, which lie in the buffer of the caller.
    bool record_pending(VkCommandBuffer command, std::uint32_t frame_index,
        VkBuffer frame_indices, VkDeviceSize frame_indices_offset,
        std::string& diagnostics) noexcept;
    // Of 16-bit indices. It can change until record_pending().
    VkBuffer index_buffer() const noexcept { return index_buffer_.buffer; }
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
    };
    // The device chunk of a copy into the index buffer.
    static constexpr std::uint32_t IndexBuffer = 0xffffffffU;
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
    // Reserves indices and enlarges the buffer for them.
    std::optional<std::uint32_t> reserve_indices(std::uint32_t count, std::string& diagnostics);
    bool grow_index_buffer(std::string& diagnostics);
    std::uint64_t release_indices(std::uint32_t first_index) noexcept;
    // The number of chunks when the address is in none of them.
    std::uint32_t chunk_of(VkDeviceAddress address) const noexcept;
    bool stage_range(std::span<const std::byte> bytes, std::uint32_t device_chunk,
        VkDeviceSize destination_offset, std::string& diagnostics);
    bool append_staging_chunk(VkDeviceSize size, std::string& diagnostics);
    void destroy_staging_chunk(StagingChunk& chunk) noexcept;

    std::uint64_t chunk_size_ = R5CanonicalGeometryArenaChunkSize;
    VkDevice device_ = VK_NULL_HANDLE;
    R5VulkanMemoryAllocator* allocator_ = nullptr;
    R5CanonicalGeometryArenaLayout layout_;
    std::vector<DeviceChunk> device_chunks_;
    std::vector<StagingChunk> pending_staging_;
    std::vector<PendingCopy> pending_copies_;
    std::vector<std::vector<StagingChunk>> retired_staging_;
    R5IndexRanges index_ranges_;
    DeviceChunk index_buffer_;
    // The smaller buffer whose contents the next frame copies to the new one.
    DeviceChunk outgrown_index_buffer_;
    std::vector<std::vector<DeviceChunk>> retired_index_buffers_;
    // Whether a frame has used index_buffer_.
    bool index_buffer_used_ = false;
    std::uint32_t current_frame_ = 0;
    struct FrameIndices
    {
        std::uint32_t first = R5NoIndices;
        std::uint32_t capacity = 0;
        std::uint32_t count = 0;
    };
    std::vector<FrameIndices> frame_indices_;
    std::uint64_t uploaded_bytes_ = 0;
};
} // namespace xray::render::r5
