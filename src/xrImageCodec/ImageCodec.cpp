#ifdef XR_MODULES
#include "xrPrelude.h"
import std.compat;
import xr.engine.pure2;
#endif
#ifndef XR_MODULES
#include "ImageCodec.h"

#include "StbImageWriteAdapter.h"
#endif

#include <climits>
#include <limits>
#include <new>
#include <utility>

namespace xray::image
{
namespace
{
constexpr std::uint32_t MaxDimension = 65535;
constexpr std::size_t MaxPixelCount = 64u * 1024u * 1024u;
constexpr std::size_t SourceBytesPerPixel = 4;
constexpr std::size_t EncodedBytesPerPixel = 3;
constexpr std::size_t TgaHeaderSize = 18;

bool CheckedMultiply(std::size_t left, std::size_t right, std::size_t& result) noexcept
{
    if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left)
        return false;
    result = left * right;
    return true;
}

bool CheckedAdd(std::size_t left, std::size_t right, std::size_t& result) noexcept
{
    if (right > std::numeric_limits<std::size_t>::max() - left)
        return false;
    result = left + right;
    return true;
}

EncodeResult Failure(EncodeError error, const char* detail)
{
    EncodeResult result;
    result.error = error;
    result.detail = detail;
    return result;
}

bool IsValid(PixelFormat format) noexcept
{
    return format == PixelFormat::R8G8B8A8_UNorm || format == PixelFormat::B8G8R8A8_UNorm;
}

bool IsValid(RowOrder order) noexcept
{
    return order == RowOrder::TopToBottom || order == RowOrder::BottomToTop;
}

bool IsValid(ImageFormat format) noexcept
{
    return format == ImageFormat::Jpeg || format == ImageFormat::Png || format == ImageFormat::Tga;
}

EncodeResult Validate(const ImageView& image, ImageFormat outputFormat, const EncodeOptions& options)
{
    if (!IsValid(image.format) || !IsValid(image.rowOrder) || !IsValid(outputFormat))
        return Failure(EncodeError::InvalidArgument, "invalid image enum value");
    if (image.pixels == nullptr || image.width == 0 || image.height == 0 || image.rowPitchBytes == 0 ||
        image.sizeBytes == 0)
        return Failure(EncodeError::InvalidArgument, "image data and dimensions must be non-zero");
    if (image.width > MaxDimension || image.height > MaxDimension)
        return Failure(EncodeError::UnsupportedDimensions, "image dimensions exceed 65535");

    std::size_t pixelCount = 0;
    if (!CheckedMultiply(static_cast<std::size_t>(image.width), static_cast<std::size_t>(image.height), pixelCount))
        return Failure(EncodeError::SizeOverflow, "source pixel count overflow");
    if (pixelCount > MaxPixelCount)
        return Failure(EncodeError::UnsupportedDimensions, "image exceeds the 64 Mi-pixel limit");
    if (outputFormat == ImageFormat::Jpeg && (options.jpegQuality < 1 || options.jpegQuality > 100))
        return Failure(EncodeError::InvalidArgument, "JPEG quality must be between 1 and 100");

    std::size_t packedRowBytes = 0;
    if (!CheckedMultiply(static_cast<std::size_t>(image.width), SourceBytesPerPixel, packedRowBytes))
        return Failure(EncodeError::SizeOverflow, "source row size overflow");
    if (image.rowPitchBytes < packedRowBytes)
        return Failure(EncodeError::InvalidArgument, "source row pitch is smaller than the pixel row");

    std::size_t precedingRows = 0;
    std::size_t requiredSpan = 0;
    if (!CheckedMultiply(static_cast<std::size_t>(image.height - 1), image.rowPitchBytes, precedingRows) ||
        !CheckedAdd(precedingRows, packedRowBytes, requiredSpan))
        return Failure(EncodeError::SizeOverflow, "source image span overflow");
    if (image.sizeBytes < requiredSpan)
        return Failure(EncodeError::InvalidArgument, "source storage is smaller than the pitched image span");

    std::size_t rgbRowBytes = 0;
    std::size_t rgbSize = 0;
    if (!CheckedMultiply(static_cast<std::size_t>(image.width), EncodedBytesPerPixel, rgbRowBytes) ||
        !CheckedMultiply(rgbRowBytes, static_cast<std::size_t>(image.height), rgbSize))
        return Failure(EncodeError::SizeOverflow, "normalized image size overflow");
    if (rgbRowBytes > static_cast<std::size_t>(INT_MAX) || image.width > static_cast<std::uint32_t>(INT_MAX) ||
        image.height > static_cast<std::uint32_t>(INT_MAX))
        return Failure(EncodeError::UnsupportedDimensions, "encoder dimensions or stride exceed INT_MAX");

    if (outputFormat == ImageFormat::Jpeg)
    {
        if (rgbSize > static_cast<std::size_t>(INT_MAX))
            return Failure(EncodeError::UnsupportedDimensions, "JPEG normalized image exceeds INT_MAX");
    }
    else if (outputFormat == ImageFormat::Png)
    {
        std::size_t pngFilteredRow = 0;
        std::size_t pngFilteredSize = 0;
        if (!CheckedAdd(rgbRowBytes, 1, pngFilteredRow) ||
            !CheckedMultiply(pngFilteredRow, static_cast<std::size_t>(image.height), pngFilteredSize))
            return Failure(EncodeError::SizeOverflow, "PNG filtered image size overflow");
        if (pngFilteredSize > static_cast<std::size_t>(INT_MAX))
            return Failure(EncodeError::UnsupportedDimensions, "PNG filtered image exceeds INT_MAX");
    }
    else if (outputFormat == ImageFormat::Tga)
    {
        std::size_t tgaSize = 0;
        if (!CheckedAdd(TgaHeaderSize, rgbSize, tgaSize))
            return Failure(EncodeError::SizeOverflow, "TGA output size overflow");
    }

    return {};
}

void NormalizeRgb(const ImageView& image, std::vector<std::uint8_t>& rgb)
{
    const std::size_t rgbRowBytes = static_cast<std::size_t>(image.width) * EncodedBytesPerPixel;
    rgb.resize(rgbRowBytes * static_cast<std::size_t>(image.height));
    const auto* source = static_cast<const std::uint8_t*>(image.pixels);

    for (std::uint32_t y = 0; y < image.height; ++y)
    {
        const std::uint32_t sourceY = image.rowOrder == RowOrder::TopToBottom ? y : image.height - 1 - y;
        const auto* sourceRow = source + static_cast<std::size_t>(sourceY) * image.rowPitchBytes;
        auto* destination = rgb.data() + static_cast<std::size_t>(y) * rgbRowBytes;
        for (std::uint32_t x = 0; x < image.width; ++x)
        {
            const auto* pixel = sourceRow + static_cast<std::size_t>(x) * SourceBytesPerPixel;
            if (image.format == PixelFormat::R8G8B8A8_UNorm)
            {
                destination[0] = pixel[0];
                destination[1] = pixel[1];
                destination[2] = pixel[2];
            }
            else
            {
                destination[0] = pixel[2];
                destination[1] = pixel[1];
                destination[2] = pixel[0];
            }
            destination += EncodedBytesPerPixel;
        }
    }
}

EncodeResult EncodeTga(const std::vector<std::uint8_t>& rgb, std::uint32_t width, std::uint32_t height)
{
    EncodeResult result;
    result.bytes.resize(TgaHeaderSize + rgb.size());
    auto* header = result.bytes.data();
    header[2] = 2; // Uncompressed true-color image.
    header[12] = static_cast<std::uint8_t>(width & 0xffu);
    header[13] = static_cast<std::uint8_t>((width >> 8u) & 0xffu);
    header[14] = static_cast<std::uint8_t>(height & 0xffu);
    header[15] = static_cast<std::uint8_t>((height >> 8u) & 0xffu);
    header[16] = 24;
    header[17] = 0x20; // Top-left origin.

    auto* destination = result.bytes.data() + TgaHeaderSize;
    for (std::size_t offset = 0; offset < rgb.size(); offset += EncodedBytesPerPixel)
    {
        destination[offset] = rgb[offset + 2];
        destination[offset + 1] = rgb[offset + 1];
        destination[offset + 2] = rgb[offset];
    }
    result.error = EncodeError::None;
    return result;
}

EncodeResult FromStbStatus(detail::StbEncodeStatus status, std::vector<std::uint8_t>&& bytes)
{
    if (status == detail::StbEncodeStatus::OutOfMemory)
        return Failure(EncodeError::OutOfMemory, "output allocation failed in image encoder callback");
    if (status != detail::StbEncodeStatus::Success || bytes.empty())
        return Failure(EncodeError::EncodeFailed, "image encoder returned no payload");

    EncodeResult result;
    result.bytes = std::move(bytes);
    result.error = EncodeError::None;
    return result;
}
} // namespace

EncodeResult EncodeImage(const ImageView& image, ImageFormat format, const EncodeOptions& options)
{
    try
    {
        EncodeResult validation = Validate(image, format, options);
        if (validation.error != EncodeError::None)
            return validation;

        std::vector<std::uint8_t> rgb;
        NormalizeRgb(image, rgb);
        if (format == ImageFormat::Tga)
            return EncodeTga(rgb, image.width, image.height);

        std::vector<std::uint8_t> encoded;
        const auto width = static_cast<int>(image.width);
        const auto height = static_cast<int>(image.height);
        detail::StbEncodeStatus status;
        if (format == ImageFormat::Jpeg)
            status = detail::EncodeJpegWithStb(rgb.data(), width, height, options.jpegQuality, encoded);
        else
        {
            const auto stride = static_cast<int>(static_cast<std::size_t>(image.width) * EncodedBytesPerPixel);
            status = detail::EncodePngWithStb(rgb.data(), width, height, stride, encoded);
        }
        return FromStbStatus(status, std::move(encoded));
    }
    catch (const std::bad_alloc&)
    {
        // This covers module-owned vectors and callback growth. stb's own internal allocator exhaustion is not
        // guaranteed to be recoverable on every supported C runtime.
        EncodeResult result;
        result.error = EncodeError::OutOfMemory;
        return result;
    }
    catch (...)
    {
        EncodeResult result;
        result.error = EncodeError::EncodeFailed;
        return result;
    }
}
} // namespace xray::image
