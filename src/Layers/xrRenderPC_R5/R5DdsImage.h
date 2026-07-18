#pragma once

#include "R5DrawPacket.h"

#include <cstddef>
#include <cstdint>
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
    TrailingLayoutMismatch,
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

DdsParseResult parse_dds(const void* bytes, std::size_t size, bool srgb_intent = false) noexcept;
const char* dds_failure_string(DdsFailure failure) noexcept;
} // namespace xray::render::r5
