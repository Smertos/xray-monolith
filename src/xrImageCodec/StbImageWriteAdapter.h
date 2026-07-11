#pragma once

#include "ImageCodec.h"

#include <cstdint>

namespace xray::image::detail
{
enum class StbEncodeStatus
{
    Success,
    OutOfMemory,
    EncodeFailed,
};

StbEncodeStatus EncodeJpegWithStb(const std::uint8_t* rgb, int width, int height, int quality,
    std::vector<std::uint8_t>& output) noexcept;
StbEncodeStatus EncodePngWithStb(const std::uint8_t* rgb, int width, int height, int strideBytes,
    std::vector<std::uint8_t>& output) noexcept;
} // namespace xray::image::detail
