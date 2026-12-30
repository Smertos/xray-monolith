#include "R5SampledImageStreaming.h"

#include <algorithm>

namespace xray::render::r5
{
namespace
{
std::size_t align_up(std::size_t value, std::size_t alignment) noexcept
{
    if (alignment <= 1)
        return value;
    const std::size_t remainder = value % alignment;
    return remainder == 0 ? value : value + (alignment - remainder);
}
}

std::uint32_t r4_texture_skipped_mips(std::string_view path, int texture_lod,
    std::span<const std::string> reduced) noexcept
{
    const bool listed = std::ranges::any_of(reduced, [path](const std::string& name) {
        return path.find(name) != std::string_view::npos;
    });
    if (listed)
        return texture_lod < 1 ? 0 : texture_lod < 3 ? 1 : 2;
    return texture_lod < 2 ? 0 : texture_lod < 4 ? 1 : 2;
}

std::uint64_t r5_texture_memory_limit(const R5TextureMemory& memory) noexcept
{
    std::uint64_t limit = memory.budget != 0 ? memory.budget / 10 * 9 :
        std::numeric_limits<std::uint64_t>::max();
    if (memory.shared && memory.system_available != 0)
    {
        const std::uint64_t room = memory.system_available > R5SystemMemoryReserve ?
            memory.system_available - R5SystemMemoryReserve : 0;
        limit = std::min(limit, memory.used + room);
    }
    return limit;
}

std::uint32_t r5_mips_over_limit(const R5PreparedSampledImage& image,
    std::uint64_t used, std::uint64_t limit) noexcept
{
    const std::uint32_t smallest = image.cutout ? 512 : 256;
    const std::uint64_t room = limit > used ? limit - used : 0;
    const std::uint32_t share = room >= R5TextureShrinkRoom ? 0 :
        room >= R5TextureShrinkRoom / 2 ? 1 : 2;
    std::uint64_t size = image.data.size();
    std::uint32_t extent = std::max(image.width, image.height);
    std::uint32_t count = 0;
    while ((count < share || size > room) && extent > smallest &&
        count + 1 < image.mip_levels)
    {
        size /= 4;
        extent /= 2;
        ++count;
    }
    return count;
}

std::uint8_t r5_largest_alpha(TextureFormat format, std::span<const std::byte> data) noexcept
{
    const auto byte = [data](std::size_t offset) { return std::to_integer<std::uint32_t>(data[offset]); };
    // The largest result over all pieces of the image. Most images end at the first one.
    const auto largest = [&](std::size_t size, auto&& alpha_at) {
        std::uint32_t result = 0;
        for (std::size_t offset = 0; offset + size <= data.size() && result != 255; offset += size)
            result = std::max(result, alpha_at(offset));
        return static_cast<std::uint8_t>(result);
    };
    switch (format)
    {
    case TextureFormat::Rgba8Unorm:
    case TextureFormat::Rgba8Srgb:
    case TextureFormat::Bgra8Unorm:
    case TextureFormat::Bgra8Srgb:
        return largest(4, [&](std::size_t pixel) { return byte(pixel + 3); });
    case TextureFormat::Bc1Unorm:
    case TextureFormat::Bc1Srgb:
        // Index 3 is transparent if the first color is not the larger one.
        return largest(8, [&](std::size_t block) -> std::uint32_t {
            const std::uint32_t first = byte(block) | (byte(block + 1) << 8U);
            const std::uint32_t second = byte(block + 2) | (byte(block + 3) << 8U);
            const std::uint32_t indices =
                byte(block + 4) & byte(block + 5) & byte(block + 6) & byte(block + 7);
            return first <= second && indices == 0xffU ? 0U : 255U;
        });
    case TextureFormat::Bc2Unorm:
    case TextureFormat::Bc2Srgb:
        return largest(16, [&](std::size_t block) {
            std::uint32_t alpha = 0;
            for (std::size_t index = block; index != block + 8; ++index)
                alpha = std::max({alpha, byte(index) & 15U, byte(index) >> 4U});
            return alpha * 17U;
        });
    case TextureFormat::Bc3Unorm:
    case TextureFormat::Bc3Srgb:
        return largest(16, [&](std::size_t block) {
            const std::uint32_t first = byte(block);
            const std::uint32_t second = byte(block + 1);
            if (first > second)
                return first;
            // Here index 7 is opaque, and the others lie between the two or are 0.
            std::uint64_t indices = 0;
            for (std::size_t index = 0; index != 6; ++index)
                indices |= std::uint64_t{byte(block + 2 + index)} << (8U * index);
            for (std::uint32_t texel = 0; texel != 16; ++texel)
            {
                if (((indices >> (3U * texel)) & 7U) == 7U)
                    return 255U;
            }
            return second;
        });
    default:
        return 255;
    }
}

R5PreparedSampledImage r5_prepare_image(
    const TextureImageDescription& source, std::uint32_t skipped_mips)
{
    const std::uint32_t skipped =
        std::min(skipped_mips, source.mip_levels > 0 ? source.mip_levels - 1 : 0);
    const std::span mips(source.subresources, source.subresource_count);
    R5PreparedSampledImage image;
    image.format = source.format;
    image.width = source.width;
    image.height = source.height;
    image.mip_levels = source.mip_levels - skipped;
    image.array_layers = source.array_layers;
    image.cube = source.cube;
    std::size_t size = 0;
    for (const TextureSubresource& mip : mips)
        size += mip.mip_level < skipped ? 0 : mip.data_size;
    image.data.reserve(size);
    for (TextureSubresource mip : mips)
    {
        if (mip.mip_level < skipped)
            continue;
        const std::byte* const first = source.data + mip.data_offset;
        mip.mip_level -= skipped;
        mip.data_offset = image.data.size();
        image.data.insert(image.data.end(), first, first + mip.data_size);
        if (mip.mip_level == 0)
        {
            image.width = mip.width;
            image.height = mip.height;
        }
        image.subresources.push_back(mip);
    }
    return image;
}

void r5_drop_mips(R5PreparedSampledImage& image, std::uint32_t count)
{
    if (count == 0 || image.mip_levels <= 1)
        return;
    R5PreparedSampledImage smaller = r5_prepare_image(image.description(), count);
    smaller.cutout = image.cutout;
    smaller.largest_alpha = image.largest_alpha;
    image = std::move(smaller);
}

R5SampledImageStreamingEntry* R5SampledImageStreamingLedger::mutable_entry(
    R5SampledImageTicket ticket) noexcept
{
    if (ticket.slot >= entries_.size())
        return nullptr;
    auto& candidate = entries_[ticket.slot];
    return candidate.occupied && candidate.generation == ticket.generation
        ? &candidate : nullptr;
}

const R5SampledImageStreamingEntry* R5SampledImageStreamingLedger::entry(
    R5SampledImageTicket ticket) const noexcept
{
    if (ticket.slot >= entries_.size())
        return nullptr;
    const auto& candidate = entries_[ticket.slot];
    return candidate.occupied && candidate.generation == ticket.generation
        ? &candidate : nullptr;
}

R5SampledImageTicket R5SampledImageStreamingLedger::reserve()
{
    for (std::uint32_t slot = 0; slot < entries_.size(); ++slot)
    {
        auto& candidate = entries_[slot];
        if (candidate.occupied)
            continue;
        candidate.occupied = true;
        candidate.residency = R5SampledImageResidency::Preparing;
        candidate.upload_value = 0;
        candidate.retire_value = 0;
        return {slot, candidate.generation};
    }
    entries_.push_back({1, R5SampledImageResidency::Preparing, 0, 0, true});
    return {static_cast<std::uint32_t>(entries_.size() - 1), 1};
}

bool R5SampledImageStreamingLedger::mark_uploading(
    R5SampledImageTicket ticket, std::uint64_t upload_value) noexcept
{
    auto* candidate = mutable_entry(ticket);
    if (!candidate || candidate->residency != R5SampledImageResidency::Preparing || upload_value == 0)
        return false;
    candidate->residency = R5SampledImageResidency::Uploading;
    candidate->upload_value = upload_value;
    return true;
}

bool R5SampledImageStreamingLedger::mark_failed(
    R5SampledImageTicket ticket) noexcept
{
    auto* candidate = mutable_entry(ticket);
    if (!candidate || candidate->residency == R5SampledImageResidency::Retiring)
        return false;
    candidate->residency = R5SampledImageResidency::Failed;
    return true;
}

bool R5SampledImageStreamingLedger::mark_reloading(
    R5SampledImageTicket ticket) noexcept
{
    auto* candidate = mutable_entry(ticket);
    if (!candidate || candidate->residency != R5SampledImageResidency::Resident)
        return false;
    candidate->residency = R5SampledImageResidency::Preparing;
    return true;
}

std::vector<R5SampledImageTicket> R5SampledImageStreamingLedger::collect_resident(
    std::uint64_t completed_upload_value) noexcept
{
    std::vector<R5SampledImageTicket> completed;
    for (std::uint32_t slot = 0; slot < entries_.size(); ++slot)
    {
        auto& candidate = entries_[slot];
        if (!candidate.occupied || candidate.residency != R5SampledImageResidency::Uploading ||
            candidate.upload_value > completed_upload_value)
            continue;
        candidate.residency = R5SampledImageResidency::Resident;
        completed.push_back({slot, candidate.generation});
    }
    return completed;
}

bool R5SampledImageStreamingLedger::retire(
    R5SampledImageTicket ticket, std::uint64_t retire_value) noexcept
{
    auto* candidate = mutable_entry(ticket);
    if (!candidate || candidate->residency == R5SampledImageResidency::Retiring)
        return false;
    candidate->residency = R5SampledImageResidency::Retiring;
    candidate->retire_value = retire_value;
    return true;
}

std::vector<R5SampledImageTicket> R5SampledImageStreamingLedger::collect_retired(
    std::uint64_t completed_retire_value) noexcept
{
    std::vector<R5SampledImageTicket> completed;
    for (std::uint32_t slot = 0; slot < entries_.size(); ++slot)
    {
        auto& candidate = entries_[slot];
        if (!candidate.occupied || candidate.residency != R5SampledImageResidency::Retiring ||
            candidate.retire_value > completed_retire_value)
            continue;
        completed.push_back({slot, candidate.generation});
        candidate.occupied = false;
        candidate.upload_value = 0;
        candidate.retire_value = 0;
        candidate.residency = R5SampledImageResidency::Failed;
        if (++candidate.generation == 0)
            candidate.generation = 1;
    }
    return completed;
}

R5SampledImageStagingLayout::R5SampledImageStagingLayout(
    std::size_t regular_chunk_size) noexcept
    : regular_chunk_size_(std::max<std::size_t>(regular_chunk_size, 1))
{
}

bool R5SampledImageStagingLayout::reserve(std::size_t size,
    std::size_t alignment, std::uint64_t completed_value,
    R5SampledImageStagingRange& range)
{
    if (size == 0)
        return false;
    collect(completed_value);
    for (std::uint32_t index = 0; index < chunks_.size(); ++index)
    {
        auto& chunk = chunks_[index];
        if (chunk.retire_value != 0)
            continue;
        const std::size_t offset = align_up(chunk.used, alignment);
        if (offset <= chunk.capacity && size <= chunk.capacity - offset)
        {
            chunk.used = offset + size;
            range = {index, offset, size};
            return true;
        }
    }
    const bool dedicated = size > regular_chunk_size_;
    const std::size_t capacity = dedicated ? align_up(size, alignment) : regular_chunk_size_;
    chunks_.push_back({capacity, size, 0, dedicated});
    range = {static_cast<std::uint32_t>(chunks_.size() - 1), 0, size};
    return true;
}

void R5SampledImageStagingLayout::submit(
    const R5SampledImageStagingRange& range, std::uint64_t retire_value) noexcept
{
    if (range.chunk < chunks_.size())
        chunks_[range.chunk].retire_value = std::max(
            chunks_[range.chunk].retire_value, retire_value);
}

void R5SampledImageStagingLayout::cancel(
    std::uint64_t retire_value) noexcept
{
    for (auto& chunk : chunks_)
    {
        if (chunk.retire_value == retire_value)
        {
            chunk.retire_value = 0;
            chunk.used = 0;
        }
    }
}

void R5SampledImageStagingLayout::collect(std::uint64_t completed_value) noexcept
{
    for (auto& chunk : chunks_)
    {
        if (chunk.retire_value != 0 && chunk.retire_value <= completed_value)
        {
            chunk.retire_value = 0;
            chunk.used = 0;
        }
    }
}

void R5SampledImageStagingLayout::truncate(std::size_t chunk_count) noexcept
{
    if (chunk_count < chunks_.size())
        chunks_.resize(chunk_count);
}

const std::vector<R5SampledImageStagingChunk>&
R5SampledImageStagingLayout::chunks() const noexcept
{
    return chunks_;
}
}
