#include "ImageCodec.h"

#include <cstdio>
extern "C"
{
#include <jpeglib.h>
}

#include <png.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace
{
using namespace xray::image;

static_assert(std::is_same_v<std::underlying_type_t<EncodeError>, std::uint8_t>);
static_assert(static_cast<std::uint8_t>(EncodeError::None) == 0);
static_assert(static_cast<std::uint8_t>(EncodeError::InvalidArgument) == 1);
static_assert(static_cast<std::uint8_t>(EncodeError::UnsupportedDimensions) == 2);
static_assert(static_cast<std::uint8_t>(EncodeError::SizeOverflow) == 3);
static_assert(static_cast<std::uint8_t>(EncodeError::OutOfMemory) == 4);
static_assert(static_cast<std::uint8_t>(EncodeError::EncodeFailed) == 5);

[[noreturn]] void Fail(const std::string& message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void Require(bool condition, const std::string& message)
{
    if (!condition)
        Fail(message);
}

void RequireFailure(const EncodeResult& result, EncodeError error, const char* context)
{
    Require(result.error == error, std::string(context) + ": wrong error");
    Require(result.bytes.empty(), std::string(context) + ": failure returned payload");
}

void RequireSuccess(const EncodeResult& result, const char* context)
{
    Require(result.error == EncodeError::None, std::string(context) + ": encode failed: " + result.detail);
    Require(!result.bytes.empty(), std::string(context) + ": success returned no payload");
}

constexpr std::array<std::array<std::uint8_t, 4>, 4> LogicalRgba = {{
    {{255, 0, 0, 17}}, {{0, 255, 0, 33}},
    {{0, 0, 255, 65}}, {{255, 255, 255, 129}},
}};

std::vector<std::uint8_t> MakePitched2x2(PixelFormat format, RowOrder order, bool trailingPadding = true)
{
    constexpr std::size_t pitch = 11;
    std::vector<std::uint8_t> pixels(trailingPadding ? pitch * 2 : pitch + 8, 0xe7);
    for (std::size_t memoryRow = 0; memoryRow < 2; ++memoryRow)
    {
        const std::size_t logicalRow = order == RowOrder::TopToBottom ? memoryRow : 1 - memoryRow;
        for (std::size_t x = 0; x < 2; ++x)
        {
            const auto& rgba = LogicalRgba[logicalRow * 2 + x];
            auto* destination = pixels.data() + memoryRow * pitch + x * 4;
            if (format == PixelFormat::R8G8B8A8_UNorm)
            {
                std::copy(rgba.begin(), rgba.end(), destination);
            }
            else
            {
                destination[0] = rgba[2];
                destination[1] = rgba[1];
                destination[2] = rgba[0];
                destination[3] = rgba[3];
            }
        }
    }
    return pixels;
}

ImageView View2x2(const std::vector<std::uint8_t>& pixels, PixelFormat format, RowOrder order)
{
    return {pixels.data(), pixels.size(), 2, 2, 11, format, order};
}

void InvalidArgumentsAndExtentsAreRejected()
{
    const std::array<std::uint8_t, 4> pixel = {{1, 2, 3, 4}};
    const ImageView valid{pixel.data(), pixel.size(), 1, 1, 4};

    ImageView input = valid;
    input.pixels = nullptr;
    RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::InvalidArgument, "null pixels");
    for (int field = 0; field != 4; ++field)
    {
        input = valid;
        if (field == 0) input.width = 0;
        if (field == 1) input.height = 0;
        if (field == 2) input.rowPitchBytes = 0;
        if (field == 3) input.sizeBytes = 0;
        RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::InvalidArgument, "zero extent");
    }

    input = valid;
    input.format = static_cast<PixelFormat>(255);
    RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::InvalidArgument, "invalid pixel format");
    input = valid;
    input.rowOrder = static_cast<RowOrder>(255);
    RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::InvalidArgument, "invalid row order");
    RequireFailure(EncodeImage(valid, static_cast<ImageFormat>(255)), EncodeError::InvalidArgument,
        "invalid output format");

    input = valid;
    input.width = 2;
    input.rowPitchBytes = 7;
    RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::InvalidArgument, "undersized pitch");

    auto exact = MakePitched2x2(PixelFormat::R8G8B8A8_UNorm, RowOrder::TopToBottom, false);
    RequireSuccess(EncodeImage(View2x2(exact, PixelFormat::R8G8B8A8_UNorm, RowOrder::TopToBottom), ImageFormat::Tga),
        "exact final-row extent");
    auto padded = MakePitched2x2(PixelFormat::R8G8B8A8_UNorm, RowOrder::TopToBottom, true);
    RequireSuccess(EncodeImage(View2x2(padded, PixelFormat::R8G8B8A8_UNorm, RowOrder::TopToBottom), ImageFormat::Tga),
        "trailing padded extent");
    input = View2x2(exact, PixelFormat::R8G8B8A8_UNorm, RowOrder::TopToBottom);
    --input.sizeBytes;
    RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::InvalidArgument, "short final row");
}

void ResourceLimitsAreRejectedBeforeReadingStorage()
{
    const std::uint8_t dummy = 0;
    ImageView input{&dummy, 1, 65536, 1, 4};
    RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::UnsupportedDimensions, "dimension cap");
    input = {&dummy, 1, static_cast<std::uint32_t>(INT_MAX) + 1u, 1, 4};
    RequireFailure(EncodeImage(input, ImageFormat::Jpeg), EncodeError::UnsupportedDimensions, "signed width cap");
    input = {&dummy, 1, 8193, 8192, 4};
    RequireFailure(EncodeImage(input, ImageFormat::Png), EncodeError::UnsupportedDimensions, "pixel cap");
    input = {&dummy, std::numeric_limits<std::size_t>::max(), 1, 2,
        std::numeric_limits<std::size_t>::max()};
    RequireFailure(EncodeImage(input, ImageFormat::Tga), EncodeError::SizeOverflow, "pitched span overflow");
}

void QualityValidationIsFormatSpecific()
{
    const std::array<std::uint8_t, 4> pixel = {{11, 22, 33, 44}};
    const ImageView view{pixel.data(), pixel.size(), 1, 1, 4};
    RequireFailure(EncodeImage(view, ImageFormat::Jpeg, {0}), EncodeError::InvalidArgument, "JPEG quality zero");
    RequireFailure(EncodeImage(view, ImageFormat::Jpeg, {101}), EncodeError::InvalidArgument, "JPEG quality 101");
    RequireSuccess(EncodeImage(view, ImageFormat::Png, {0}), "PNG ignores JPEG quality");
    RequireSuccess(EncodeImage(view, ImageFormat::Tga, {101}), "TGA ignores JPEG quality");
}

void TgaBytesAreExactForBothSourceLayouts()
{
    constexpr std::array<std::uint8_t, 30> expected = {{
        0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 24, 0x20,
        0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255,
    }};
    for (PixelFormat format : {PixelFormat::R8G8B8A8_UNorm, PixelFormat::B8G8R8A8_UNorm})
    {
        for (RowOrder order : {RowOrder::TopToBottom, RowOrder::BottomToTop})
        {
            const auto pixels = MakePitched2x2(format, order);
            const auto result = EncodeImage(View2x2(pixels, format, order), ImageFormat::Tga);
            RequireSuccess(result, "TGA encode");
            Require(result.bytes.size() == expected.size(), "TGA contains row padding or wrong header size");
            Require(std::equal(result.bytes.begin(), result.bytes.end(), expected.begin()),
                "TGA header/orientation/BGR payload differs from exact fixture");
        }
    }
}

std::uint32_t ReadBigEndian32(const std::uint8_t* bytes)
{
    return (static_cast<std::uint32_t>(bytes[0]) << 24u) |
        (static_cast<std::uint32_t>(bytes[1]) << 16u) |
        (static_cast<std::uint32_t>(bytes[2]) << 8u) | bytes[3];
}

std::vector<std::uint8_t> DecodePngRgba(const std::vector<std::uint8_t>& encoded, std::uint32_t& width,
    std::uint32_t& height)
{
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, encoded.data(), encoded.size()))
        Fail(std::string("libpng rejected xrImageCodec header: ") + image.message);
    width = image.width;
    height = image.height;
    image.format = PNG_FORMAT_RGBA;
    std::vector<std::uint8_t> decoded(PNG_IMAGE_SIZE(image));
    if (!png_image_finish_read(&image, nullptr, decoded.data(), 0, nullptr))
    {
        const std::string error = image.message;
        png_image_free(&image);
        Fail(std::string("libpng rejected xrImageCodec pixels: ") + error);
    }
    png_image_free(&image);
    return decoded;
}

void PngHasCorrectStructureAndPixels()
{
    constexpr std::array<std::uint8_t, 8> signature = {{137, 80, 78, 71, 13, 10, 26, 10}};
    constexpr std::array<std::uint8_t, 16> expectedRgba = {{
        255, 0, 0, 255, 0, 255, 0, 255,
        0, 0, 255, 255, 255, 255, 255, 255,
    }};
    for (PixelFormat format : {PixelFormat::R8G8B8A8_UNorm, PixelFormat::B8G8R8A8_UNorm})
    {
        for (RowOrder order : {RowOrder::TopToBottom, RowOrder::BottomToTop})
        {
            const auto pixels = MakePitched2x2(format, order);
            const auto result = EncodeImage(View2x2(pixels, format, order), ImageFormat::Png);
            RequireSuccess(result, "PNG encode");
            Require(result.bytes.size() > 33, "PNG lacks IHDR/payload");
            Require(std::equal(signature.begin(), signature.end(), result.bytes.begin()), "wrong PNG signature");
            Require(ReadBigEndian32(result.bytes.data() + 8) == 13, "PNG IHDR length is not 13");
            Require(std::memcmp(result.bytes.data() + 12, "IHDR", 4) == 0, "PNG first chunk is not IHDR");
            Require(ReadBigEndian32(result.bytes.data() + 16) == 2 &&
                ReadBigEndian32(result.bytes.data() + 20) == 2, "PNG IHDR dimensions are wrong");
            std::uint32_t width = 0;
            std::uint32_t height = 0;
            const auto decoded = DecodePngRgba(result.bytes, width, height);
            Require(width == 2 && height == 2, "decoded PNG dimensions are wrong");
            Require(decoded.size() == expectedRgba.size() &&
                    std::equal(decoded.begin(), decoded.end(), expectedRgba.begin()),
                "decoded PNG pixels changed format, row order, alpha policy, or padding handling");
        }
    }
}

void InitJpegMemorySource(j_decompress_ptr decoder, const std::vector<std::uint8_t>& bytes)
{
    if (decoder->src == nullptr)
        decoder->src = static_cast<jpeg_source_mgr*>((*decoder->mem->alloc_small)(
            reinterpret_cast<j_common_ptr>(decoder), JPOOL_PERMANENT, sizeof(jpeg_source_mgr)));
    decoder->src->init_source = [](j_decompress_ptr) {};
    decoder->src->fill_input_buffer = [](j_decompress_ptr state) -> boolean {
        static const JOCTET eoi[] = {0xff, JPEG_EOI};
        state->src->next_input_byte = eoi;
        state->src->bytes_in_buffer = sizeof(eoi);
        return TRUE;
    };
    decoder->src->skip_input_data = [](j_decompress_ptr state, long count) {
        if (count <= 0) return;
        const auto skip = std::min<std::size_t>(static_cast<std::size_t>(count), state->src->bytes_in_buffer);
        state->src->next_input_byte += skip;
        state->src->bytes_in_buffer -= skip;
    };
    decoder->src->resync_to_restart = jpeg_resync_to_restart;
    decoder->src->term_source = [](j_decompress_ptr) {};
    decoder->src->next_input_byte = bytes.data();
    decoder->src->bytes_in_buffer = bytes.size();
}

std::vector<std::uint8_t> DecodeJpegRgb(const std::vector<std::uint8_t>& encoded, std::uint32_t& width,
    std::uint32_t& height)
{
    jpeg_decompress_struct decoder{};
    jpeg_error_mgr errors{};
    decoder.err = jpeg_std_error(&errors);
    jpeg_create_decompress(&decoder);
    InitJpegMemorySource(&decoder, encoded);
    Require(jpeg_read_header(&decoder, TRUE) == JPEG_HEADER_OK, "libjpeg rejected JPEG header");
    width = decoder.image_width;
    height = decoder.image_height;
    decoder.out_color_space = JCS_RGB;
    jpeg_start_decompress(&decoder);
    std::vector<std::uint8_t> decoded(static_cast<std::size_t>(decoder.output_width) * decoder.output_height * 3);
    while (decoder.output_scanline < decoder.output_height)
    {
        JSAMPROW row = decoded.data() + static_cast<std::size_t>(decoder.output_scanline) * decoder.output_width * 3;
        jpeg_read_scanlines(&decoder, &row, 1);
    }
    jpeg_finish_decompress(&decoder);
    jpeg_destroy_decompress(&decoder);
    return decoded;
}

std::vector<std::uint8_t> MakeJpegFixture(std::uint32_t width, std::uint32_t height)
{
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = 0; x < width; ++x)
        {
            auto* pixel = pixels.data() + (static_cast<std::size_t>(y) * width + x) * 4;
            const auto& color = LogicalRgba[(y >= height / 2 ? 2 : 0) + (x >= width / 2 ? 1 : 0)];
            std::copy(color.begin(), color.end(), pixel);
        }
    }
    return pixels;
}

void JpegHasCorrectMarkersDimensionsAndApproximateColors()
{
    constexpr std::uint32_t width = 32;
    constexpr std::uint32_t height = 24;
    const auto pixels = MakeJpegFixture(width, height);
    const ImageView view{pixels.data(), pixels.size(), width, height, width * 4};
    const auto low = EncodeImage(view, ImageFormat::Jpeg, {1});
    const auto high = EncodeImage(view, ImageFormat::Jpeg, {100});
    RequireSuccess(low, "JPEG quality 1");
    RequireSuccess(high, "JPEG quality 100");
    Require(low.bytes != high.bytes, "JPEG quality 1 and 100 produced identical payloads");
    Require(high.bytes.size() >= 4 && high.bytes[0] == 0xff && high.bytes[1] == 0xd8 &&
        high.bytes[high.bytes.size() - 2] == 0xff && high.bytes.back() == JPEG_EOI,
        "JPEG SOI/EOI markers are missing");

    std::uint32_t decodedWidth = 0;
    std::uint32_t decodedHeight = 0;
    const auto decoded = DecodeJpegRgb(high.bytes, decodedWidth, decodedHeight);
    Require(decodedWidth == width && decodedHeight == height, "JPEG SOF/decode dimensions are wrong");
    const auto check = [&](std::uint32_t x, std::uint32_t y, const std::array<std::uint8_t, 4>& expected) {
        const auto* actual = decoded.data() + (static_cast<std::size_t>(y) * width + x) * 3;
        for (std::size_t channel = 0; channel < 3; ++channel)
            Require(std::abs(static_cast<int>(actual[channel]) - expected[channel]) <= 25,
                "quality-100 JPEG interior color exceeds tolerance");
    };
    check(4, 4, LogicalRgba[0]);
    check(width - 5, 4, LogicalRgba[1]);
    check(4, height - 5, LogicalRgba[2]);
    check(width - 5, height - 5, LogicalRgba[3]);
}

void EncodersAreReentrantAcrossThreads()
{
    struct Reference
    {
        PixelFormat pixelFormat;
        RowOrder rowOrder;
        ImageFormat imageFormat;
        int jpegQuality;
        std::vector<std::uint8_t> bytes;
    };
    std::vector<Reference> references;
    const auto addReference = [&](PixelFormat pixelFormat, RowOrder rowOrder, ImageFormat imageFormat,
                                  int jpegQuality) {
        const auto pixels = MakePitched2x2(pixelFormat, rowOrder);
        const auto result = EncodeImage(View2x2(pixels, pixelFormat, rowOrder), imageFormat, {jpegQuality});
        RequireSuccess(result, "serial concurrency reference encode");
        references.push_back({pixelFormat, rowOrder, imageFormat, jpegQuality, result.bytes});
    };
    for (PixelFormat pixelFormat : {PixelFormat::R8G8B8A8_UNorm, PixelFormat::B8G8R8A8_UNorm})
    {
        for (RowOrder rowOrder : {RowOrder::TopToBottom, RowOrder::BottomToTop})
        {
            addReference(pixelFormat, rowOrder, ImageFormat::Jpeg, 37);
            addReference(pixelFormat, rowOrder, ImageFormat::Jpeg, 91);
            addReference(pixelFormat, rowOrder, ImageFormat::Png, 73);
            addReference(pixelFormat, rowOrder, ImageFormat::Tga, 73);
        }
    }

    std::array<bool, 8> passed{};
    std::vector<std::thread> threads;
    for (std::size_t threadIndex = 0; threadIndex < passed.size(); ++threadIndex)
    {
        threads.emplace_back([&, threadIndex] {
            bool success = true;
            for (int iteration = 0; iteration < 32; ++iteration)
            {
                for (std::size_t offset = 0; offset < references.size(); ++offset)
                {
                    const auto& reference = references[(offset + threadIndex) % references.size()];
                    const auto pixels = MakePitched2x2(reference.pixelFormat, reference.rowOrder);
                    const auto result = EncodeImage(
                        View2x2(pixels, reference.pixelFormat, reference.rowOrder), reference.imageFormat,
                        {reference.jpegQuality});
                    success = success && result.error == EncodeError::None && result.bytes == reference.bytes;
                }
            }
            passed[threadIndex] = success;
        });
    }
    for (auto& thread : threads)
        thread.join();
    Require(std::all_of(passed.begin(), passed.end(), [](bool value) { return value; }),
        "concurrent encoding diverged from deterministic serial references");
}
} // namespace

int main()
{
    InvalidArgumentsAndExtentsAreRejected();
    ResourceLimitsAreRejectedBeforeReadingStorage();
    QualityValidationIsFormatSpecific();
    TgaBytesAreExactForBothSourceLayouts();
    PngHasCorrectStructureAndPixels();
    JpegHasCorrectMarkersDimensionsAndApproximateColors();
    EncodersAreReentrantAcrossThreads();
    return EXIT_SUCCESS;
}
