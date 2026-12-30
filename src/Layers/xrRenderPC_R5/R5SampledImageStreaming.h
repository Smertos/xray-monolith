#pragma once

#include "R5DrawPacket.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
struct R5PreparedSampledImage
{
    TextureFormat format = TextureFormat::Rgba8Unorm;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mip_levels = 0;
    std::uint32_t array_layers = 0;
    bool cube = false;
    // Its alpha cuts out a shape, such as grass or a fence.
    bool cutout = false;
    // See r5_largest_alpha.
    std::uint8_t largest_alpha = 255;
    std::vector<std::byte> data;
    std::vector<TextureSubresource> subresources;

    TextureImageDescription description() const noexcept
    {
        return {format, width, height, mip_levels, array_layers, cube,
            data.data(), data.size(), subresources.data(), subresources.size()};
    }
};

// R4 get_texture_load_lod: how many of the largest mips the texture_lod setting
// skips. A texture whose path contains an entry of reduce_lod_texture_list loses
// them at lower settings. Both sides are lower case with backslashes.
std::uint32_t r4_texture_skipped_mips(std::string_view path, int texture_lod,
    std::span<const std::string> reduced) noexcept;

struct R5TextureMemory
{
    // What this process uses, with the textures that wait for their upload.
    std::uint64_t used = 0;
    // What the driver allows it in total, or 0 when that is not known.
    std::uint64_t budget = 0;
    // The GPU takes its memory from the system.
    bool shared = false;
    // What the system still has, or 0 when that is not known.
    std::uint64_t system_available = 0;
};

// On shared memory the system must keep this much, for the game and the rest.
inline constexpr std::uint64_t R5SystemMemoryReserve = 1ULL << 30U;

// How much the process may use before textures must shrink. It leaves a share
// of the budget for render targets and geometry.
std::uint64_t r5_texture_memory_limit(const R5TextureMemory& memory) noexcept;

// With less room than this below the limit, new textures lose one mip, and with
// less than half of it two. So all of them lose a little, and not the last ones
// everything.
inline constexpr std::uint64_t R5TextureShrinkRoom = 512ULL << 20U;

// How many mips an image must lose to stay within the limit. Images stop at 256
// pixels and then use the memory anyway: in a compressed format that is at most
// 90 KB. Cut-out ones stop at 512, because their smaller mips hold several
// shapes in a few pixels, which turn into solid blobs.
std::uint32_t r5_mips_over_limit(const R5PreparedSampledImage& image,
    std::uint64_t used, std::uint64_t limit) noexcept;

// What the system can still give without swapping, or 0 when that is not known.
std::uint64_t r5_available_system_memory() noexcept;

// No texel of any mip has more alpha than this. The result can be too high, but
// never too low. Formats that no cut-out surface has count as opaque.
std::uint8_t r5_largest_alpha(TextureFormat format, std::span<const std::byte> data) noexcept;

// A copy without the largest mips, which it does not read. Always keeps the last one.
R5PreparedSampledImage r5_prepare_image(
    const TextureImageDescription& source, std::uint32_t skipped_mips);

// Removes the largest mips, but always keeps the last one.
void r5_drop_mips(R5PreparedSampledImage& image, std::uint32_t count);

enum class R5SampledImageResidency : std::uint8_t
{
    Preparing,
    Uploading,
    Resident,
    Failed,
    Retiring,
};

struct R5SampledImageTicket
{
    std::uint32_t slot = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t generation = 0;

    auto operator<=>(const R5SampledImageTicket&) const = default;
};

struct R5SampledImageStreamingEntry
{
    std::uint32_t generation = 1;
    R5SampledImageResidency residency = R5SampledImageResidency::Failed;
    std::uint64_t upload_value = 0;
    std::uint64_t retire_value = 0;
    bool occupied = false;
};

// Pure state ledger shared by the Vulkan runtime and unit tests. All callbacks
// carry a generation-qualified ticket so a late worker result can never
// publish into a recycled texture slot.
class R5SampledImageStreamingLedger
{
public:
    R5SampledImageTicket reserve();
    bool mark_uploading(R5SampledImageTicket ticket,
        std::uint64_t upload_value) noexcept;
    bool mark_failed(R5SampledImageTicket ticket) noexcept;
    // For an image that is loaded again while its old version stays in use.
    bool mark_reloading(R5SampledImageTicket ticket) noexcept;
    std::vector<R5SampledImageTicket> collect_resident(
        std::uint64_t completed_upload_value) noexcept;
    bool retire(R5SampledImageTicket ticket,
        std::uint64_t retire_value) noexcept;
    std::vector<R5SampledImageTicket> collect_retired(
        std::uint64_t completed_retire_value) noexcept;
    const R5SampledImageStreamingEntry* entry(
        R5SampledImageTicket ticket) const noexcept;

private:
    R5SampledImageStreamingEntry* mutable_entry(
        R5SampledImageTicket ticket) noexcept;
    std::vector<R5SampledImageStreamingEntry> entries_;
};

struct R5SampledImageStagingRange
{
    std::uint32_t chunk = 0;
    std::size_t offset = 0;
    std::size_t size = 0;

    auto operator<=>(const R5SampledImageStagingRange&) const = default;
};

struct R5SampledImageStagingChunk
{
    std::size_t capacity = 0;
    std::size_t used = 0;
    std::uint64_t retire_value = 0;
    bool dedicated = false;
};

// Persistent staging layout. Chunks are reset only after their batch timeline
// value completes; oversized uploads receive one reusable dedicated chunk.
class R5SampledImageStagingLayout
{
public:
    explicit R5SampledImageStagingLayout(
        std::size_t regular_chunk_size = 32u * 1024u * 1024u) noexcept;

    bool reserve(std::size_t size, std::size_t alignment,
        std::uint64_t completed_value,
        R5SampledImageStagingRange& range);
    void submit(const R5SampledImageStagingRange& range,
        std::uint64_t retire_value) noexcept;
    void cancel(std::uint64_t retire_value) noexcept;
    void collect(std::uint64_t completed_value) noexcept;
    // Forgets chunks past the first chunk_count, which have no buffer behind them.
    void truncate(std::size_t chunk_count) noexcept;
    const std::vector<R5SampledImageStagingChunk>& chunks() const noexcept;

private:
    std::size_t regular_chunk_size_ = 0;
    std::vector<R5SampledImageStagingChunk> chunks_;
};
}
