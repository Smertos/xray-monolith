#ifdef XR_MODULES
#include <string.h>
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.r5.pure;
import xr.third.vulkan;
#endif
#ifndef XR_MODULES
#include <volk.h>

#include "R5CanonicalGeometryArena.h"
#endif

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

bool R5CanonicalGeometryArenaLayout::reserve(std::uint64_t vertex_bytes,
    std::uint64_t index_bytes,
    R5CanonicalGeometryArenaReservation& reservation) noexcept
{
    if (chunk_size_ == 0 || vertex_bytes == 0)
        return false;
    try
    {
        R5CanonicalGeometryArenaLayout candidate = *this;
        R5CanonicalGeometryArenaReservation result;
        if (!candidate.reserve_range(vertex_bytes, 16, result.vertices) ||
            (index_bytes != 0 &&
                !candidate.reserve_range(index_bytes, 4, result.indices)))
        {
            return false;
        }
        *this = std::move(candidate);
        reservation = result;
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

void R5CanonicalGeometryArenaLayout::retain_chunk(std::uint32_t chunk) noexcept
{
    ++live_ranges_[chunk];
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
    }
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

void R5CanonicalGeometryArena::cancel_pending(
    const R5CanonicalGeometryArenaAddresses& addresses) noexcept
{
    const std::size_t cancelled = std::erase_if(pending_copies_, [&](const PendingCopy& copy)
    {
        const VkDeviceAddress begin =
            device_chunks_[copy.device_chunk].address + copy.destination_offset;
        const auto inside = [&](VkDeviceAddress address) {
            return address >= begin && address - begin < copy.size; };
        return inside(addresses.vertices) || inside(addresses.indices);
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
    std::uint64_t freed = 0;
    for (const VkDeviceAddress address : {addresses.vertices, addresses.indices})
    {
        const std::uint32_t chunk = chunk_of(address);
        if (chunk != device_chunks_.size())
            freed += release_range(chunk);
    }
    return freed;
}

bool R5CanonicalGeometryArena::append_staging_chunk(VkDeviceSize size,
    bool dedicated, std::uint32_t& index, std::string& diagnostics)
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
    chunk.dedicated = dedicated;
    index = static_cast<std::uint32_t>(pending_staging_.size());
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
    const R5CanonicalGeometryArenaRange& destination,
    std::string& diagnostics)
{
    if (bytes.empty() || bytes.size() != destination.size)
        return false;

    VkDeviceSize source_offset = 0;
    std::uint32_t staging_index = 0;
    const bool dedicated = bytes.size() > chunk_size_;
    if (!dedicated && !pending_staging_.empty() &&
        !pending_staging_.back().dedicated)
    {
        std::uint64_t aligned = 0;
        auto& chunk = pending_staging_.back();
        if (align_up(chunk.used, 16, aligned) &&
            aligned <= chunk.size && bytes.size() <= chunk.size - aligned)
        {
            staging_index = static_cast<std::uint32_t>(
                pending_staging_.size() - 1);
            source_offset = aligned;
        }
        else if (!append_staging_chunk(chunk_size_, false, staging_index,
                     diagnostics))
        {
            return false;
        }
    }
    else
    {
        std::uint64_t staging_size = chunk_size_;
        if (dedicated && !align_up(bytes.size(), 16, staging_size))
            return false;
        if (!append_staging_chunk(staging_size, dedicated, staging_index,
                diagnostics))
        {
            return false;
        }
    }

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
        pending_copies_.push_back({staging_index, destination.chunk,
            source_offset, destination.offset, destination.size});
    }
    catch (...)
    {
        set_failure(diagnostics, "track canonical geometry copy");
        return false;
    }
    return true;
}

bool R5CanonicalGeometryArena::stage(std::span<const std::byte> vertices,
    std::span<const std::byte> indices,
    R5CanonicalGeometryArenaAddresses& addresses,
    std::string& diagnostics, VkDeviceAddress shared_indices) noexcept
{
    diagnostics.clear();
    const std::uint32_t shared_chunk = chunk_of(shared_indices);
    const bool shares = shared_chunk != device_chunks_.size();
    if (!allocator_ || device_ == VK_NULL_HANDLE || vertices.empty() ||
        indices.empty() != shares)
    {
        set_failure(diagnostics, "stage canonical geometry before initialization");
        return false;
    }
    try
    {
        R5CanonicalGeometryArenaReservation reservation;
        if (!layout_.reserve(vertices.size(), indices.size(), reservation))
        {
            set_failure(diagnostics, "reserve canonical geometry");
            return false;
        }
        if (!ensure_device_chunks(diagnostics) ||
            !stage_range(vertices, reservation.vertices, diagnostics) ||
            (!shares && !stage_range(indices, reservation.indices, diagnostics)))
        {
            release_range(reservation.vertices.chunk);
            if (!shares)
                release_range(reservation.indices.chunk);
            return false;
        }
        if (shares)
            layout_.retain_chunk(shared_chunk);
        addresses = {
            device_chunks_[reservation.vertices.chunk].address +
                reservation.vertices.offset,
            shares ? shared_indices :
                device_chunks_[reservation.indices.chunk].address +
                    reservation.indices.offset,
        };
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
    for (auto& chunk : retired_staging_[frame_index])
        destroy_staging_chunk(chunk);
    retired_staging_[frame_index].clear();
}

bool R5CanonicalGeometryArena::record_pending(VkCommandBuffer command,
    std::uint32_t frame_index, std::string& diagnostics) noexcept
{
    diagnostics.clear();
    if (!allocator_ || command == VK_NULL_HANDLE ||
        frame_index >= retired_staging_.size())
    {
        set_failure(diagnostics, "record canonical geometry copies");
        return false;
    }
    if (pending_copies_.empty())
        return true;
    try
    {
        std::vector<VkBufferMemoryBarrier2> barriers;
        barriers.reserve(pending_copies_.size());
        for (const auto& copy : pending_copies_)
        {
            const VkBufferCopy2 region = {
                .sType = VK_STRUCTURE_TYPE_BUFFER_COPY_2,
                .srcOffset = copy.source_offset,
                .dstOffset = copy.destination_offset,
                .size = copy.size,
            };
            const VkCopyBufferInfo2 copy_info = {
                .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2,
                .srcBuffer = pending_staging_[copy.staging_chunk].buffer,
                .dstBuffer = device_chunks_[copy.device_chunk].buffer,
                .regionCount = 1,
                .pRegions = &region,
            };
            vkCmdCopyBuffer2(command, &copy_info);
            barriers.push_back({
                .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                .dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                .dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT,
                .buffer = device_chunks_[copy.device_chunk].buffer,
                .offset = copy.destination_offset,
                .size = copy.size,
            });
            uploaded_bytes_ += copy.size;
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
