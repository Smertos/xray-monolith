#pragma once

#include "R5DrawPacket.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace xray::render::r5
{
enum class DdsFailure : std::uint8_t
{
    None,
    NullInput,
    TruncatedHeader,
    InvalidMagic,
    InvalidHeader,
    UnsupportedDimension,
    UnsupportedFormat,
    InvalidMipCount,
    InvalidArraySize,
    SizeOverflow,
    TruncatedPayload,
    OutOfMemory,
};

struct DdsParseResult
{
    DdsFailure failure = DdsFailure::None;
    std::size_t failure_offset = 0;
    SampledImageInfo info;
    std::vector<TextureSubresource> subresources;
    const std::byte* payload = nullptr;
    std::size_t payload_size = 0;

    explicit operator bool() const noexcept { return failure == DdsFailure::None; }
    TextureImageDescription image_description() const noexcept;
};

// Accepts only the pixels that the renderer samples as they are.
DdsParseResult parse_dds(const void* bytes, std::size_t size) noexcept;
// For the files of the game: accepts what R4 does. Turns uncompressed pixels of 8,
// 16, or 24 bits, or of 32 bits without alpha, into 32-bit BGRA, as D3DX does,
// because Vulkan devices need not sample most of these layouts. The result points
// into the file, or into "expanded" if the pixels had to change.
DdsParseResult parse_dds_file(
    std::span<const std::byte> file, std::vector<std::byte>& expanded) noexcept;
// A file of 32-bit pixels: blue, green, red, alpha.
std::vector<std::byte> make_bgra_dds(const std::vector<std::byte>& pixels, std::uint32_t width, std::uint32_t height);

const char* dds_failure_string(DdsFailure failure) noexcept;
} // namespace xray::render::r5
