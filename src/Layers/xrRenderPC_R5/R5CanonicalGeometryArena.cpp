#include <volk.h>

#include "R5CanonicalGeometryArena.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <limits>
#include <string_view>
#include <utility>

namespace xray::render::r5
{
namespace
{
bool align_up(std::uint64_t value, std::uint64_t alignment,
    std::uint64_t& aligned) noexcept
{
    if (alignment == 0 || (alignment & (alignment - 1)) != 0)
        return false;
    const std::uint64_t mask = alignment - 1;
    if (value > std::numeric_limits<std::uint64_t>::max() - mask)
        return false;
    aligned = (value + mask) & ~mask;
    return true;
}

void set_failure(std::string& diagnostics, std::string_view operation,
    VkResult result = VK_ERROR_UNKNOWN)
{
    diagnostics.assign(operation);
    if (result != VK_ERROR_UNKNOWN)
    {
        diagnostics.append(" failed with VkResult ");
        diagnostics.append(std::to_string(static_cast<int>(result)));
    }
}
}

R5CanonicalGeometryArenaLayout::R5CanonicalGeometryArenaLayout(
    std::uint64_t chunk_size) noexcept
    : chunk_size_(chunk_size)
{
}

bool R5CanonicalGeometryArenaLayout::reserve(
    std::uint64_t size, R5CanonicalGeometryArenaRange& range) noexcept
{
    if (chunk_size_ == 0 || size == 0)
        return false;
    try
    {
        R5CanonicalGeometryArenaLayout candidate = *this;
        R5CanonicalGeometryArenaRange result;
        if (!candidate.reserve_range(size, 16, result))
            return false;
        *this = std::move(candidate);
        range = result;
        return true;
    }
    catch (...)
    {
        return false;
    }
}

std::span<const R5CanonicalGeometryArenaChunk>
R5CanonicalGeometryArenaLayout::chunks() const noexcept
{
    return chunks_;
}

R5CanonicalGeometryArenaStatistics
R5CanonicalGeometryArenaLayout::statistics() const noexcept
{
    R5CanonicalGeometryArenaStatistics result;
    for (std::size_t index = 0; index != chunks_.size(); ++index)
    {
        if (chunks_[index].size == 0)
            continue;
        ++result.chunk_count;
        result.allocated_bytes += chunks_[index].size;
        result.used_bytes += used_[index];
        if (chunks_[index].dedicated)
            ++result.oversize_chunk_count;
    }
    return result;
}

bool R5CanonicalGeometryArenaLayout::release_range(std::uint32_t chunk) noexcept
{
    if (chunk >= chunks_.size() || live_ranges_[chunk] == 0 ||
        --live_ranges_[chunk] != 0)
    {
        return false;
    }
    chunks_[chunk] = {};
    used_[chunk] = 0;
    if (active_regular_chunk_ == chunk)
        active_regular_chunk_.reset();
    return true;
}

bool R5CanonicalGeometryArenaLayout::reserve_range(std::uint64_t size,
    std::uint64_t alignment, R5CanonicalGeometryArenaRange& range)
{
    if (size > chunk_size_)
    {
        std::uint64_t dedicated_size = 0;
        if (!align_up(size, 16, dedicated_size))
            return false;
        std::uint32_t chunk = 0;
        if (!append_chunk(dedicated_size, true, chunk))
            return false;
        used_[chunk] = size;
        ++live_ranges_[chunk];
        range = {chunk, 0, size};
        return true;
    }

    std::uint32_t chunk = 0;
    std::uint64_t offset = 0;
    if (active_regular_chunk_)
    {
        chunk = *active_regular_chunk_;
        if (!align_up(used_[chunk], alignment, offset))
            return false;
    }
    if (!active_regular_chunk_ || offset > chunk_size_ - size)
    {
        if (!append_chunk(chunk_size_, false, chunk))
            return false;
        active_regular_chunk_ = chunk;
        offset = 0;
    }
    used_[chunk] = offset + size;
    ++live_ranges_[chunk];
    range = {chunk, offset, size};
    return true;
}

bool R5CanonicalGeometryArenaLayout::append_chunk(std::uint64_t size,
    bool dedicated, std::uint32_t& index)
{
    const auto free_chunk = std::ranges::find(
        chunks_, 0U, &R5CanonicalGeometryArenaChunk::size);
    if (free_chunk != chunks_.end())
    {
        index = static_cast<std::uint32_t>(free_chunk - chunks_.begin());
        *free_chunk = {size, dedicated};
        return true;
    }
    if (chunks_.size() >= std::numeric_limits<std::uint32_t>::max())
        return false;
    // reserve() works on a copy, so a throw here cannot leave the sizes uneven.
    index = static_cast<std::uint32_t>(chunks_.size());
    chunks_.push_back({size, dedicated});
    used_.push_back(0);
    live_ranges_.push_back(0);
    return true;
}

R5IndexRanges::Ranges::iterator R5IndexRanges::around(std::uint32_t index) noexcept
{
    const auto next = ranges_.upper_bound(index);
    if (next == ranges_.begin())
        return ranges_.end();
    const auto range = std::prev(next);
    return index - range->first < range->second.count ? range : ranges_.end();
}

std::uint32_t R5IndexRanges::end() const noexcept
{
    return ranges_.empty() ? 0 : ranges_.rbegin()->first + ranges_.rbegin()->second.count;
}

std::optional<std::uint32_t> R5IndexRanges::reserve(std::uint32_t count, std::uint32_t capacity)
{
    if (count == 0 || count >= R5NoIndices - end())
        return std::nullopt;
    std::uint32_t first = end();
    if (first + count > capacity)
    {
        std::uint32_t gap = 0;
        for (const auto& [start, range] : ranges_)
        {
            if (start - gap >= count)
            {
                first = gap;
                break;
            }
            gap = start + range.count;
        }
    }
    ranges_.emplace(first, Range{count, 1});
    used_ += count;
    return first;
}

bool R5IndexRanges::retain(std::uint32_t index) noexcept
{
    const auto range = around(index);
    if (range == ranges_.end())
        return false;
    ++range->second.users;
    return true;
}

bool R5IndexRanges::release(std::uint32_t index) noexcept
{
    const auto range = around(index);
    if (range == ranges_.end() || --range->second.users != 0)
        return false;
    used_ -= range->second.count;
    ranges_.erase(range);
    return true;
}

R5CanonicalGeometryArena::R5CanonicalGeometryArena(
    std::uint64_t chunk_size) noexcept
    : chunk_size_(chunk_size), layout_(chunk_size)
{
}

R5CanonicalGeometryArena::~R5CanonicalGeometryArena()
{
    shutdown();
}

bool R5CanonicalGeometryArena::initialize(VkDevice device,
    R5VulkanMemoryAllocator& allocator, std::uint32_t frame_count) noexcept
{
    if (device_ != VK_NULL_HANDLE || device == VK_NULL_HANDLE ||
        !allocator.valid() || frame_count == 0 || chunk_size_ == 0)
    {
        return false;
    }
    try
    {
        retired_staging_.resize(frame_count);
        retired_index_buffers_.resize(frame_count);
        frame_indices_.resize(frame_count);
    }
    catch (...)
    {
        return false;
    }
    device_ = device;
    allocator_ = &allocator;
    return true;
}

void R5CanonicalGeometryArena::shutdown() noexcept
{
    if (allocator_)
    {
        for (auto& chunk : pending_staging_)
            destroy_staging_chunk(chunk);
        for (auto& frame : retired_staging_)
        {
            for (auto& chunk : frame)
                destroy_staging_chunk(chunk);
        }
        for (auto& chunk : device_chunks_)
            allocator_->destroy_buffer(chunk.buffer, chunk.memory);
        for (auto& frame : retired_index_buffers_)
        {
            for (auto& buffer : frame)
                allocator_->destroy_buffer(buffer.buffer, buffer.memory);
        }
        for (DeviceChunk* buffer : {&index_buffer_, &outgrown_index_buffer_})
        {
            if (buffer->buffer != VK_NULL_HANDLE)
                allocator_->destroy_buffer(buffer->buffer, buffer->memory);
        }
    }
    index_buffer_ = {};
    outgrown_index_buffer_ = {};
    index_buffer_used_ = false;
    index_ranges_ = {};
    retired_index_buffers_.clear();
    frame_indices_.clear();
    current_frame_ = 0;
    pending_copies_.clear();
    pending_staging_.clear();
    retired_staging_.clear();
    device_chunks_.clear();
    layout_ = R5CanonicalGeometryArenaLayout(chunk_size_);
    device_ = VK_NULL_HANDLE;
    allocator_ = nullptr;
    uploaded_bytes_ = 0;
}

bool R5CanonicalGeometryArena::ensure_device_chunks(
    std::string& diagnostics)
{
    const auto chunks = layout_.chunks();
    device_chunks_.resize(chunks.size());
    for (std::size_t index = 0; index != chunks.size(); ++index)
    {
        const auto& layout_chunk = chunks[index];
        if (layout_chunk.size == 0 || device_chunks_[index].buffer != VK_NULL_HANDLE)
            continue;
        DeviceChunk chunk;
        const VkBufferCreateInfo buffer_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = layout_chunk.size,
            .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        };
        const VkResult result = allocator_->create_buffer(buffer_info,
            R5VulkanMemoryUsage::Device, "R5 canonical geometry arena",
            chunk.buffer, chunk.memory);
        if (result != VK_SUCCESS)
        {
            set_failure(diagnostics, "create canonical geometry chunk", result);
            return false;
        }
        chunk.size = layout_chunk.size;
        const VkBufferDeviceAddressInfo address_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
            .buffer = chunk.buffer,
        };
        chunk.address = vkGetBufferDeviceAddress(device_, &address_info);
        if (chunk.address == 0)
        {
            allocator_->destroy_buffer(chunk.buffer, chunk.memory);
            set_failure(diagnostics, "query canonical geometry device address");
            return false;
        }
        device_chunks_[index] = std::move(chunk);
    }
    return true;
}

std::uint64_t R5CanonicalGeometryArena::release_range(std::uint32_t chunk) noexcept
{
    if (!layout_.release_range(chunk) || chunk >= device_chunks_.size())
        return 0;
    // A mesh can be destroyed before any frame has recorded its upload.
    std::erase_if(pending_copies_, [chunk](const PendingCopy& copy)
        { return copy.device_chunk == chunk; });
    DeviceChunk& freed = device_chunks_[chunk];
    const std::uint64_t size = freed.size;
    if (freed.buffer != VK_NULL_HANDLE)
        allocator_->destroy_buffer(freed.buffer, freed.memory);
    freed = {};
    return size;
}

// A buffer that no frame has used can go at once. A frame that has recorded a draw
// may still read the others, so they wait like the staging memory.
bool R5CanonicalGeometryArena::grow_index_buffer(std::string& diagnostics)
{
    constexpr VkDeviceSize minimum = 1024U * 1024U;
    const VkDeviceSize needed = VkDeviceSize{index_ranges_.end()} * sizeof(std::uint16_t);
    if (needed <= index_buffer_.size)
        return true;
    DeviceChunk grown;
    // Models that come after the level need little.
    grown.size = std::max(minimum, needed + needed / 8U);
    const VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = grown.size,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    const VkResult result = allocator_->create_buffer(buffer_info,
        R5VulkanMemoryUsage::Device, "R5 index buffer", grown.buffer, grown.memory);
    if (result != VK_SUCCESS)
    {
        set_failure(diagnostics, "create index buffer", result);
        return false;
    }
    if (index_buffer_used_)
        outgrown_index_buffer_ = std::move(index_buffer_);
    else if (index_buffer_.buffer != VK_NULL_HANDLE)
        allocator_->destroy_buffer(index_buffer_.buffer, index_buffer_.memory);
    index_buffer_ = std::move(grown);
    index_buffer_used_ = false;
    return true;
}

std::optional<std::uint32_t> R5CanonicalGeometryArena::reserve_indices(
    std::uint32_t count, std::string& diagnostics)
{
    const auto first = index_ranges_.reserve(count,
        static_cast<std::uint32_t>(std::min<VkDeviceSize>(
            index_buffer_.size / sizeof(std::uint16_t), R5NoIndices)));
    if (!first)
        set_failure(diagnostics, "reserve indices");
    else if (!grow_index_buffer(diagnostics))
    {
        index_ranges_.release(*first);
        return std::nullopt;
    }
    return first;
}

std::uint64_t R5CanonicalGeometryArena::release_indices(std::uint32_t first_index) noexcept
{
    if (!index_ranges_.release(first_index))
        return 0;
    // A mesh can be destroyed before any frame has recorded its upload.
    std::erase_if(pending_copies_, [this](const PendingCopy& copy) {
        return copy.device_chunk == IndexBuffer && !index_ranges_.contains(
            static_cast<std::uint32_t>(copy.destination_offset / sizeof(std::uint16_t)));
    });
    // When only the ranges of frames are left, the buffer goes. The next world gets a
    // new one. But the draws of a frame in the making already point into this one.
    std::uint64_t of_frames = 0;
    for (const FrameIndices& frame : frame_indices_)
        of_frames += frame.capacity;
    if (index_ranges_.used() != of_frames || index_buffer_.buffer == VK_NULL_HANDLE ||
        frame_indices_[current_frame_].count != 0)
        return 0;
    const std::uint64_t size = index_buffer_.size;
    for (DeviceChunk* buffer : {&index_buffer_, &outgrown_index_buffer_})
    {
        if (buffer->buffer != VK_NULL_HANDLE)
            retired_index_buffers_[current_frame_].push_back(std::move(*buffer));
        *buffer = {};
    }
    index_buffer_used_ = false;
    index_ranges_ = {};
    std::ranges::fill(frame_indices_, FrameIndices{});
    return size;
}

std::uint32_t R5CanonicalGeometryArena::chunk_of(VkDeviceAddress address) const noexcept
{
    const auto chunk = std::ranges::find_if(device_chunks_,
        [address](const DeviceChunk& candidate)
        {
            return candidate.address != 0 && address >= candidate.address &&
                address - candidate.address < candidate.size;
        });
    return static_cast<std::uint32_t>(chunk - device_chunks_.begin());
}

bool R5CanonicalGeometryArena::stage_indices(std::span<const std::uint16_t> indices,
    std::uint32_t& first_index, std::string& diagnostics) noexcept
{
    if (!allocator_ || device_ == VK_NULL_HANDLE || indices.empty() || indices.size() >= R5NoIndices)
    {
        set_failure(diagnostics, "stage indices before initialization");
        return false;
    }
    try
    {
        const auto first = reserve_indices(static_cast<std::uint32_t>(indices.size()), diagnostics);
        if (!first)
            return false;
        first_index = *first;
        if (stage_range(std::as_bytes(indices), IndexBuffer,
                VkDeviceSize{*first} * sizeof(std::uint16_t), diagnostics))
            return true;
        release_indices(*first);
    }
    catch (...)
    {
        set_failure(diagnostics, "stage indices");
    }
    return false;
}

void R5CanonicalGeometryArena::cancel_pending(
    const R5CanonicalGeometryArenaAddresses& addresses) noexcept
{
    const std::size_t cancelled = std::erase_if(pending_copies_, [&](const PendingCopy& copy)
    {
        const bool indices = copy.device_chunk == IndexBuffer;
        const VkDeviceAddress begin = copy.destination_offset +
            (indices ? 0 : device_chunks_[copy.device_chunk].address);
        const VkDeviceAddress address = !indices ? addresses.vertices :
            VkDeviceAddress{addresses.first_index} * sizeof(std::uint16_t);
        return address >= begin && address - begin < copy.size;
    });
    if (cancelled == 0 || !pending_copies_.empty())
        return;
    for (auto& chunk : pending_staging_)
        destroy_staging_chunk(chunk);
    pending_staging_.clear();
}

std::uint64_t R5CanonicalGeometryArena::release(
    const R5CanonicalGeometryArenaAddresses& addresses) noexcept
{
    const std::uint32_t chunk = chunk_of(addresses.vertices);
    return release_indices(addresses.first_index) +
        (chunk != device_chunks_.size() ? release_range(chunk) : 0);
}

bool R5CanonicalGeometryArena::append_staging_chunk(VkDeviceSize size,
    std::string& diagnostics)
{
    if (pending_staging_.size() >= std::numeric_limits<std::uint32_t>::max())
    {
        set_failure(diagnostics, "track canonical geometry staging chunk");
        return false;
    }
    StagingChunk chunk;
    const VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    const VkResult result = allocator_->create_buffer(buffer_info,
        R5VulkanMemoryUsage::Upload, "R5 canonical geometry staging",
        chunk.buffer, chunk.memory);
    if (result != VK_SUCCESS || !chunk.memory.mapped)
    {
        if (result == VK_SUCCESS)
            allocator_->destroy_buffer(chunk.buffer, chunk.memory);
        set_failure(diagnostics, "create canonical geometry staging", result);
        return false;
    }
    chunk.size = size;
    try
    {
        pending_staging_.push_back(std::move(chunk));
    }
    catch (...)
    {
        allocator_->destroy_buffer(chunk.buffer, chunk.memory);
        set_failure(diagnostics, "track canonical geometry staging chunk");
        return false;
    }
    return true;
}

bool R5CanonicalGeometryArena::stage_range(std::span<const std::byte> bytes,
    std::uint32_t device_chunk, VkDeviceSize destination_offset, std::string& diagnostics)
{

    VkDeviceSize source_offset = 0;
    bool fits = false;
    if (!pending_staging_.empty())
    {
        const StagingChunk& last = pending_staging_.back();
        std::uint64_t aligned = 0;
        fits = align_up(last.used, 16, aligned) && aligned <= last.size &&
            bytes.size() <= last.size - aligned;
        if (fits)
            source_offset = aligned;
    }
    // While the game runs, a frame uploads a few models or none, and the first write
    // to new memory of an integrated GPU can cost time for all of it. A level load
    // soon reaches the largest size.
    constexpr std::uint64_t first_size = 1024 * 1024;
    std::uint64_t staging_size = 0;
    if (!fits && (!align_up(bytes.size(), 16, staging_size) ||
            !append_staging_chunk(std::max(staging_size, std::min(chunk_size_,
                pending_staging_.empty() ? first_size : pending_staging_.back().size * 2)),
                diagnostics)))
    {
        return false;
    }

    const auto staging_index = static_cast<std::uint32_t>(pending_staging_.size() - 1);
    auto& staging = pending_staging_[staging_index];
    std::memcpy(static_cast<std::byte*>(staging.memory.mapped) + source_offset,
        bytes.data(), bytes.size());
    if (!(staging.memory.properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        const VkResult result = allocator_->flush(
            staging.memory, source_offset, bytes.size());
        if (result != VK_SUCCESS)
        {
            set_failure(diagnostics, "flush canonical geometry staging", result);
            return false;
        }
    }
    staging.used = std::max(staging.used,
        source_offset + static_cast<VkDeviceSize>(bytes.size()));
    try
    {
        pending_copies_.push_back({staging_index, device_chunk,
            source_offset, destination_offset, bytes.size()});
    }
    catch (...)
    {
        set_failure(diagnostics, "track canonical geometry copy");
        return false;
    }
    return true;
}

bool R5CanonicalGeometryArena::stage(std::span<const std::byte> vertices,
    std::span<const std::uint16_t> indices,
    R5CanonicalGeometryArenaAddresses& addresses,
    std::string& diagnostics, std::uint32_t shared_indices) noexcept
{
    diagnostics.clear();
    const bool shares = index_ranges_.contains(shared_indices);
    if (!allocator_ || device_ == VK_NULL_HANDLE || vertices.empty() ||
        indices.empty() != shares || indices.size() >= R5NoIndices)
    {
        set_failure(diagnostics, "stage canonical geometry before initialization");
        return false;
    }
    try
    {
        R5CanonicalGeometryArenaRange range;
        if (!layout_.reserve(vertices.size(), range))
        {
            set_failure(diagnostics, "reserve canonical geometry");
            return false;
        }
        std::optional<std::uint32_t> first_index;
        if (ensure_device_chunks(diagnostics) &&
            stage_range(vertices, range.chunk, range.offset, diagnostics))
        {
            if (shares && index_ranges_.retain(shared_indices))
                first_index = shared_indices;
            else if (std::uint32_t own = 0; !shares && stage_indices(indices, own, diagnostics))
                first_index = own;
        }
        if (!first_index)
        {
            // Other meshes can live in the chunk, so its copy would stay.
            cancel_pending({device_chunks_[range.chunk].address + range.offset, R5NoIndices});
            release_range(range.chunk);
            return false;
        }
        addresses = {device_chunks_[range.chunk].address + range.offset, *first_index};
        return true;
    }
    catch (...)
    {
        set_failure(diagnostics, "stage canonical geometry");
        return false;
    }
}

void R5CanonicalGeometryArena::begin_frame(std::uint32_t frame_index) noexcept
{
    if (!allocator_ || frame_index >= retired_staging_.size())
        return;
    current_frame_ = frame_index;
    frame_indices_[frame_index].count = 0;
    for (auto& chunk : retired_staging_[frame_index])
        destroy_staging_chunk(chunk);
    retired_staging_[frame_index].clear();
    for (auto& buffer : retired_index_buffers_[frame_index])
        allocator_->destroy_buffer(buffer.buffer, buffer.memory);
    retired_index_buffers_[frame_index].clear();
}

bool R5CanonicalGeometryArena::reserve_frame_indices(std::uint32_t frame_index,
    std::uint32_t count, std::uint32_t& first_index, std::string& diagnostics) noexcept
{
    diagnostics.clear();
    if (!allocator_ || frame_index >= frame_indices_.size())
    {
        set_failure(diagnostics, "reserve frame indices before initialization");
        return false;
    }
    FrameIndices& frame = frame_indices_[frame_index];
    frame.count = 0;
    if (count == 0)
        return true;
    try
    {
        if (count > frame.capacity)
        {
            constexpr std::uint32_t minimum = 4096;
            index_ranges_.release(frame.first);
            frame = {};
            const std::uint32_t capacity = std::max(minimum, count + count / 4U);
            const auto first = reserve_indices(capacity, diagnostics);
            if (!first)
                return false;
            frame = {.first = *first, .capacity = capacity};
        }
        frame.count = count;
        first_index = frame.first;
        return true;
    }
    catch (...)
    {
        set_failure(diagnostics, "reserve frame indices");
        return false;
    }
}

bool R5CanonicalGeometryArena::record_pending(VkCommandBuffer command,
    std::uint32_t frame_index, VkBuffer frame_indices,
    VkDeviceSize frame_indices_offset, std::string& diagnostics) noexcept
{
    diagnostics.clear();
    if (!allocator_ || command == VK_NULL_HANDLE ||
        frame_index >= retired_staging_.size())
    {
        set_failure(diagnostics, "record canonical geometry copies");
        return false;
    }
    const FrameIndices& frame = frame_indices_[frame_index];
    index_buffer_used_ = index_buffer_.buffer != VK_NULL_HANDLE;
    if (pending_copies_.empty() && frame.count == 0 &&
        outgrown_index_buffer_.buffer == VK_NULL_HANDLE)
        return true;
    const auto record_copy = [command](VkBuffer source, VkDeviceSize source_offset,
                                 VkBuffer destination, VkDeviceSize destination_offset,
                                 VkDeviceSize size) {
        const VkBufferCopy2 region = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_COPY_2,
            .srcOffset = source_offset,
            .dstOffset = destination_offset,
            .size = size,
        };
        const VkCopyBufferInfo2 copy_info = {
            .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2,
            .srcBuffer = source,
            .dstBuffer = destination,
            .regionCount = 1,
            .pRegions = &region,
        };
        vkCmdCopyBuffer2(command, &copy_info);
    };
    try
    {
        std::vector<VkBufferMemoryBarrier2> barriers;
        barriers.reserve(pending_copies_.size() + 1);
        if (outgrown_index_buffer_.buffer != VK_NULL_HANDLE)
        {
            // Earlier frames wrote the old buffer, and the copies below write to
            // free places in what this one copies.
            const VkMemoryBarrier2 written = {
                .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT |
                    VK_ACCESS_2_TRANSFER_WRITE_BIT,
            };
            const VkDependencyInfo dependency = {
                .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                .memoryBarrierCount = 1,
                .pMemoryBarriers = &written,
            };
            vkCmdPipelineBarrier2(command, &dependency);
            record_copy(outgrown_index_buffer_.buffer, 0, index_buffer_.buffer, 0,
                outgrown_index_buffer_.size);
            vkCmdPipelineBarrier2(command, &dependency);
            retired_index_buffers_[frame_index].push_back(std::move(outgrown_index_buffer_));
            outgrown_index_buffer_ = {};
        }
        for (const auto& copy : pending_copies_)
        {
            uploaded_bytes_ += copy.size;
            if (copy.device_chunk == IndexBuffer)
            {
                record_copy(pending_staging_[copy.staging_chunk].buffer, copy.source_offset,
                    index_buffer_.buffer, copy.destination_offset, copy.size);
                continue;
            }
            record_copy(pending_staging_[copy.staging_chunk].buffer, copy.source_offset,
                device_chunks_[copy.device_chunk].buffer, copy.destination_offset, copy.size);
            barriers.push_back({
                .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                // The skinning reads the vertices of animated models.
                .dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                .dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT,
                .buffer = device_chunks_[copy.device_chunk].buffer,
                .offset = copy.destination_offset,
                .size = copy.size,
            });
        }
        if (frame.count != 0)
        {
            record_copy(frame_indices, frame_indices_offset, index_buffer_.buffer,
                VkDeviceSize{frame.first} * sizeof(std::uint16_t),
                VkDeviceSize{frame.count} * sizeof(std::uint16_t));
        }
        if (index_buffer_.buffer != VK_NULL_HANDLE)
        {
            barriers.push_back({
                .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                .dstStageMask = VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                .dstAccessMask = VK_ACCESS_2_INDEX_READ_BIT,
                .buffer = index_buffer_.buffer,
                .offset = 0,
                .size = VK_WHOLE_SIZE,
            });
        }
        const VkDependencyInfo dependency = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .bufferMemoryBarrierCount =
                static_cast<std::uint32_t>(barriers.size()),
            .pBufferMemoryBarriers = barriers.data(),
        };
        vkCmdPipelineBarrier2(command, &dependency);

        auto& retired = retired_staging_[frame_index];
        retired.insert(retired.end(),
            std::make_move_iterator(pending_staging_.begin()),
            std::make_move_iterator(pending_staging_.end()));
        pending_staging_.clear();
        pending_copies_.clear();
        return true;
    }
    catch (...)
    {
        set_failure(diagnostics, "record canonical geometry copies");
        return false;
    }
}

R5CanonicalGeometryArenaRuntimeStatistics
R5CanonicalGeometryArena::statistics() const noexcept
{
    R5CanonicalGeometryArenaRuntimeStatistics result;
    result.device = layout_.statistics();
    for (const DeviceChunk* buffer : {&index_buffer_, &outgrown_index_buffer_})
        result.device.allocated_bytes += buffer->size;
    result.device.used_bytes += index_ranges_.used() * sizeof(std::uint16_t);
    for (const auto& chunk : pending_staging_)
        result.staging_allocated_bytes += chunk.size;
    for (const auto& frame : retired_staging_)
    {
        for (const auto& chunk : frame)
            result.staging_allocated_bytes += chunk.size;
    }
    for (const auto& copy : pending_copies_)
        result.pending_bytes += copy.size;
    result.uploaded_bytes = uploaded_bytes_;
    return result;
}

void R5CanonicalGeometryArena::destroy_staging_chunk(
    StagingChunk& chunk) noexcept
{
    if (allocator_)
        allocator_->destroy_buffer(chunk.buffer, chunk.memory);
    chunk = {};
}
} // namespace xray::render::r5
