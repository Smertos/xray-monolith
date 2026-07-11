#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace xray::image
{
enum class PixelFormat : std::uint8_t
{
    R8G8B8A8_UNorm = 0,
    B8G8R8A8_UNorm = 1,
};

enum class RowOrder : std::uint8_t
{
    TopToBottom = 0,
    BottomToTop = 1,
};

enum class ImageFormat : std::uint8_t
{
    Jpeg = 0,
    Png = 1,
    Tga = 2,
};

enum class EncodeError : std::uint8_t
{
    None = 0,
    InvalidArgument = 1,
    UnsupportedDimensions = 2,
    SizeOverflow = 3,
    OutOfMemory = 4,
    EncodeFailed = 5,
};

struct ImageView
{
    // Borrowed pixel storage; it only needs to remain valid for the synchronous EncodeImage call.
    const void* pixels = nullptr;
    // Available storage extent. It may exceed the final byte touched by the pitched image.
    std::size_t sizeBytes = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t rowPitchBytes = 0;
    PixelFormat format = PixelFormat::R8G8B8A8_UNorm;
    // Describes how source rows are arranged in memory; encoded output is always top-to-bottom.
    RowOrder rowOrder = RowOrder::TopToBottom;
};

struct EncodeOptions
{
    // Valid range is 1..100 for JPEG. It is ignored for PNG and TGA.
    int jpegQuality = 90;
};

struct EncodeResult
{
    // A successful result has non-empty bytes and error == None. Every failure has empty bytes.
    std::vector<std::uint8_t> bytes;
    EncodeError error = EncodeError::None;
    std::string detail;
};

// Encodes at most 65535 pixels per dimension and 64 * 1024 * 1024 pixels in total. JPEG and PNG
// additionally reject inputs that exceed their signed internal buffer limits. Source alpha is ignored,
// so all supported outputs represent opaque RGB pixels.
//
// Calls are synchronous and may run concurrently: encoder configuration is immutable and private to
// each call. OutOfMemory covers allocations owned by this module and its output callback. Exhaustion in
// stb's internal allocator is not guaranteed to be recoverable on every C runtime; the pixel cap bounds
// that exposure.
EncodeResult EncodeImage(const ImageView& image, ImageFormat format, const EncodeOptions& options = {});
} // namespace xray::image
