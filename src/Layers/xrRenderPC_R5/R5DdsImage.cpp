#include "R5DdsImage.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <new>

namespace xray::render::r5
{
namespace
{
constexpr std::uint32_t fourcc(char a, char b, char c, char d) noexcept
{
    return static_cast<std::uint8_t>(a) | (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b)) << 8) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(c)) << 16) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(d)) << 24);
}

constexpr std::uint32_t DdsMagic = fourcc('D', 'D', 'S', ' ');
constexpr std::uint32_t DdpfAlphaPixels = 0x1;
constexpr std::uint32_t DdpfAlpha = 0x2;
constexpr std::uint32_t DdpfFourCc = 0x4;
constexpr std::uint32_t DdpfRgb = 0x40;
constexpr std::uint32_t DdpfLuminance = 0x20000;
constexpr std::uint32_t DdsCaps2Cubemap = 0x00000200;
constexpr std::uint32_t DdsCaps2CubemapAllFaces = 0x0000fc00;
constexpr std::uint32_t DdsCaps2Volume = 0x00200000;
constexpr std::uint32_t D3d10ResourceDimensionTexture2D = 3;
constexpr std::uint32_t D3d11ResourceMiscTextureCube = 0x4;

std::uint32_t read_u32(const std::byte* bytes) noexcept
{
    std::uint32_t value = 0;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

DdsParseResult failure(DdsFailure reason, std::size_t offset) noexcept
{
    DdsParseResult result;
    result.failure = reason;
    result.failure_offset = offset;
    return result;
}

bool add_size(std::size_t left, std::size_t right, std::size_t& value) noexcept
{
    if (right > std::numeric_limits<std::size_t>::max() - left)
        return false;
    value = left + right;
    return true;
}

bool subresource_size(TextureFormat format, std::uint32_t width, std::uint32_t height,
    std::size_t& value) noexcept
{
    const std::uint64_t blocks_x = texture_format_compressed(format) ?
        (static_cast<std::uint64_t>(width) + 3u) / 4u : width;
    const std::uint64_t blocks_y = texture_format_compressed(format) ?
        (static_cast<std::uint64_t>(height) + 3u) / 4u : height;
    const std::uint64_t bytes = blocks_x * blocks_y * texture_format_block_bytes(format);
    if (bytes == 0 || bytes > std::numeric_limits<std::size_t>::max())
        return false;
    value = static_cast<std::size_t>(bytes);
    return true;
}

bool map_dxgi(std::uint32_t dxgi, TextureFormat& format) noexcept
{
    switch (dxgi)
    {
    case 28: format = TextureFormat::Rgba8Unorm; return true;
    case 29: format = TextureFormat::Rgba8Srgb; return true;
    case 65: format = TextureFormat::A8Unorm; return true;
    case 87: format = TextureFormat::Bgra8Unorm; return true;
    case 91: format = TextureFormat::Bgra8Srgb; return true;
    case 71: format = TextureFormat::Bc1Unorm; return true;
    case 72: format = TextureFormat::Bc1Srgb; return true;
    case 74: format = TextureFormat::Bc2Unorm; return true;
    case 75: format = TextureFormat::Bc2Srgb; return true;
    case 77: format = TextureFormat::Bc3Unorm; return true;
    case 78: format = TextureFormat::Bc3Srgb; return true;
    case 80: format = TextureFormat::Bc4Unorm; return true;
    case 83: format = TextureFormat::Bc5Unorm; return true;
    default: return false;
    }
}

// Returns the file with 32-bit pixels, which is "file" itself if it needs no change.
std::span<const std::byte> expand_dds_pixels(
    std::span<const std::byte> file, std::vector<std::byte>& expanded)
{
    constexpr std::size_t header_size = 128;
    if (file.size() < header_size || read_u32(file.data()) != DdsMagic)
        return file;
    const std::uint32_t flags = read_u32(file.data() + 80);
    const std::uint32_t bits = read_u32(file.data() + 88);
    const bool gray = (flags & DdpfLuminance) != 0;
    const std::size_t pixel_size = bits / 8;
    if ((flags & DdpfFourCc) != 0 || (!gray && (flags & DdpfRgb) == 0) ||
        (bits != 8 && bits != 16 && bits != 24 &&
            (bits != 32 || (flags & DdpfAlphaPixels) != 0)))
    {
        return file;
    }
    // Blue, green, red, alpha.
    std::array<std::uint32_t, 4> masks;
    for (std::size_t channel = 0; channel != 3; ++channel)
        masks[channel] = read_u32(file.data() + (gray ? 92 : 100 - channel * 4));
    masks[3] = (flags & DdpfAlphaPixels) != 0 ? read_u32(file.data() + 104) : 0;

    expanded.assign(file.begin(), file.begin() + header_size);
    constexpr std::array<std::uint32_t, 7> format = {DdpfRgb | DdpfAlphaPixels, 0, 32,
        0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000};
    std::memcpy(expanded.data() + 80, format.data(), sizeof(format));
    expanded.reserve(header_size + (file.size() - header_size) / pixel_size * 4);
    for (std::size_t offset = header_size; file.size() - offset >= pixel_size; offset += pixel_size)
    {
        std::uint32_t pixel = 0;
        std::memcpy(&pixel, file.data() + offset, pixel_size);
        for (std::size_t channel = 0; channel != masks.size(); ++channel)
        {
            const std::uint32_t mask = masks[channel];
            const int shift = std::countr_zero(mask);
            if (mask == 0)
            {
                // A format without alpha is opaque.
                expanded.push_back(static_cast<std::byte>(channel == 3 ? 255 : 0));
                continue;
            }
            const std::uint32_t largest = mask >> shift;
            const std::uint32_t value = (pixel & mask) >> shift;
            expanded.push_back(static_cast<std::byte>((value * 255 + largest / 2) / largest));
        }
    }
    return expanded;
}
} // namespace

TextureImageDescription DdsParseResult::image_description() const noexcept
{
    return { info.format, info.width, info.height, info.mip_levels, info.array_layers, info.cube,
        payload, payload_size, subresources.data(), subresources.size() };
}

std::vector<std::byte> make_bgra_dds(const std::vector<std::byte>& pixels, std::uint32_t width, std::uint32_t height)
{
    std::array<std::uint32_t, 32> header = {};
    header[0] = DdsMagic;
    header[1] = 124; // size of the header
    header[2] = 0x0000100f; // caps, height, width, pitch, pixel format
    header[3] = height;
    header[4] = width;
    header[5] = width * 4;
    header[19] = 32; // size of the pixel format
    header[20] = DdpfRgb | DdpfAlphaPixels;
    header[22] = 32;
    header[23] = 0x00ff0000;
    header[24] = 0x0000ff00;
    header[25] = 0x000000ff;
    header[26] = 0xff000000;
    header[27] = 0x1000; // texture

    std::vector<std::byte> file(sizeof(header) + pixels.size());
    std::memcpy(file.data(), header.data(), sizeof(header));
    std::memcpy(file.data() + sizeof(header), pixels.data(), pixels.size());
    return file;
}

DdsParseResult parse_dds(const void* input, std::size_t size) noexcept
{
    if (!input && size != 0)
        return failure(DdsFailure::NullInput, 0);
    if (size < 128)
        return failure(DdsFailure::TruncatedHeader, size);

    const auto* bytes = static_cast<const std::byte*>(input);
    if (read_u32(bytes) != DdsMagic)
        return failure(DdsFailure::InvalidMagic, 0);
    if (read_u32(bytes + 4) != 124 || read_u32(bytes + 76) != 32)
        return failure(DdsFailure::InvalidHeader, 4);

    const std::uint32_t height = read_u32(bytes + 12);
    const std::uint32_t width = read_u32(bytes + 16);
    const std::uint32_t depth = read_u32(bytes + 24);
    std::uint32_t mip_levels = read_u32(bytes + 28);
    const std::uint32_t pixel_flags = read_u32(bytes + 80);
    const std::uint32_t pixel_fourcc = read_u32(bytes + 84);
    const std::uint32_t rgb_bits = read_u32(bytes + 88);
    const std::uint32_t red_mask = read_u32(bytes + 92);
    const std::uint32_t green_mask = read_u32(bytes + 96);
    const std::uint32_t blue_mask = read_u32(bytes + 100);
    const std::uint32_t alpha_mask = read_u32(bytes + 104);
    const std::uint32_t caps2 = read_u32(bytes + 112);

    if (mip_levels == 0)
        mip_levels = 1;
    // The slices of a volume follow each other like the layers of an array.
    // Smaller mips would have fewer slices.
    const bool volume = depth > 1 || (caps2 & DdsCaps2Volume);
    if (width == 0 || height == 0 || (volume && (depth == 0 || mip_levels != 1)))
        return failure(DdsFailure::UnsupportedDimension, 12);
    std::uint32_t maximum_mips = 1;
    for (std::uint32_t dimension = std::max(width, height); dimension > 1; dimension >>= 1)
        ++maximum_mips;
    if (mip_levels > maximum_mips)
        return failure(DdsFailure::InvalidMipCount, 28);

    TextureFormat format = TextureFormat::Rgba8Unorm;
    std::uint32_t array_layers = volume ? depth : 1;
    bool cube = false;
    std::size_t payload_offset = 128;
    if ((pixel_flags & DdpfFourCc) && pixel_fourcc == fourcc('D', 'X', '1', '0'))
    {
        if (size < 148)
            return failure(DdsFailure::TruncatedHeader, size);
        const std::uint32_t dxgi_format = read_u32(bytes + 128);
        const std::uint32_t resource_dimension = read_u32(bytes + 132);
        const std::uint32_t misc_flag = read_u32(bytes + 136);
        array_layers = read_u32(bytes + 140);
        const std::uint32_t misc_flags2 = read_u32(bytes + 144);
        if (!map_dxgi(dxgi_format, format))
            return failure(DdsFailure::UnsupportedFormat, 128);
        if (resource_dimension != D3d10ResourceDimensionTexture2D)
            return failure(DdsFailure::UnsupportedDimension, 132);
        if (array_layers == 0)
            return failure(DdsFailure::InvalidArraySize, 140);
        if (misc_flag & D3d11ResourceMiscTextureCube)
        {
            if (array_layers > std::numeric_limits<std::uint32_t>::max() / 6u)
                return failure(DdsFailure::SizeOverflow, 140);
            array_layers *= 6u;
            cube = true;
        }
        if ((misc_flags2 & 0x7u) > 4u)
            return failure(DdsFailure::InvalidHeader, 144);
        if (cube && (array_layers % 6u) != 0)
            return failure(DdsFailure::InvalidArraySize, 140);
        payload_offset = 148;
    }
    else if (pixel_flags & DdpfFourCc)
    {
        switch (pixel_fourcc)
        {
        case fourcc('D', 'X', 'T', '1'): format = TextureFormat::Bc1Unorm; break;
        case fourcc('D', 'X', 'T', '2'):
        case fourcc('D', 'X', 'T', '3'): format = TextureFormat::Bc2Unorm; break;
        case fourcc('D', 'X', 'T', '4'):
        case fourcc('D', 'X', 'T', '5'): format = TextureFormat::Bc3Unorm; break;
        case fourcc('A', 'T', 'I', '1'):
        case fourcc('B', 'C', '4', 'U'): format = TextureFormat::Bc4Unorm; break;
        case fourcc('A', 'T', 'I', '2'):
        case fourcc('B', 'C', '5', 'U'): format = TextureFormat::Bc5Unorm; break;
        default: return failure(DdsFailure::UnsupportedFormat, 84);
        }
        if (caps2 & DdsCaps2Cubemap)
        {
            if ((caps2 & DdsCaps2CubemapAllFaces) != DdsCaps2CubemapAllFaces)
                return failure(DdsFailure::UnsupportedDimension, 112);
            array_layers = 6;
            cube = true;
        }
    }
    else if (pixel_flags == DdpfAlpha)
    {
        if (rgb_bits != 8 || red_mask != 0 || green_mask != 0 || blue_mask != 0 ||
            alpha_mask != 0x000000ff)
        {
            return failure(DdsFailure::UnsupportedFormat, 88);
        }
        format = TextureFormat::A8Unorm;
        if (caps2 & DdsCaps2Cubemap)
        {
            if ((caps2 & DdsCaps2CubemapAllFaces) != DdsCaps2CubemapAllFaces)
                return failure(DdsFailure::UnsupportedDimension, 112);
            array_layers = 6;
            cube = true;
        }
    }
    else if ((pixel_flags & DdpfRgb) && (pixel_flags & DdpfAlphaPixels) && rgb_bits == 32)
    {
        if (red_mask == 0x000000ff && green_mask == 0x0000ff00 &&
            blue_mask == 0x00ff0000 && alpha_mask == 0xff000000)
        {
            format = TextureFormat::Rgba8Unorm;
        }
        else if (red_mask == 0x00ff0000 && green_mask == 0x0000ff00 &&
            blue_mask == 0x000000ff && alpha_mask == 0xff000000)
        {
            format = TextureFormat::Bgra8Unorm;
        }
        else
            return failure(DdsFailure::UnsupportedFormat, 88);
        if (caps2 & DdsCaps2Cubemap)
        {
            if ((caps2 & DdsCaps2CubemapAllFaces) != DdsCaps2CubemapAllFaces)
                return failure(DdsFailure::UnsupportedDimension, 112);
            array_layers = 6;
            cube = true;
        }
    }
    else
        return failure(DdsFailure::UnsupportedFormat, 80);

    DdsParseResult result;
    try
    {
        const auto build_layout = [&](std::uint32_t layout_mips,
                                      std::size_t& cursor) -> DdsFailure
        {
            if (array_layers >
                std::numeric_limits<std::size_t>::max() / layout_mips)
                return DdsFailure::SizeOverflow;
            result.subresources.clear();
            result.subresources.reserve(
                static_cast<std::size_t>(array_layers) * layout_mips);
            cursor = payload_offset;
            for (std::uint32_t layer = 0; layer < array_layers; ++layer)
            {
                std::uint32_t mip_width = width;
                std::uint32_t mip_height = height;
                for (std::uint32_t mip = 0; mip < layout_mips; ++mip)
                {
                    std::size_t bytes_required = 0;
                    std::size_t end = 0;
                    if (!subresource_size(format, mip_width, mip_height,
                            bytes_required) ||
                        !add_size(cursor, bytes_required, end))
                        return DdsFailure::SizeOverflow;
                    if (end > size)
                        return DdsFailure::TruncatedPayload;
                    result.subresources.push_back({mip, layer, mip_width,
                        mip_height, cursor - payload_offset, bytes_required});
                    cursor = end;
                    mip_width = std::max(1u, mip_width >> 1);
                    mip_height = std::max(1u, mip_height >> 1);
                }
            }
            return DdsFailure::None;
        };

        std::size_t cursor = payload_offset;
        DdsFailure layout_failure = build_layout(mip_levels, cursor);
        if (layout_failure != DdsFailure::None)
            return failure(layout_failure, cursor);
        // Some legacy X-Ray DDS assets declare only the first eight mips but
        // retain the complete block-compressed tail in the payload. Accept it
        // only when the bytes exactly describe the full mathematically valid
        // mip chain. D3DX ignores other data behind the pixels, which many
        // particle textures have.
        if (cursor != size && mip_levels < maximum_mips && !volume)
        {
            std::size_t full_cursor = payload_offset;
            layout_failure = build_layout(maximum_mips, full_cursor);
            if (layout_failure == DdsFailure::None && full_cursor == size)
            {
                mip_levels = maximum_mips;
                cursor = full_cursor;
            }
            else
                build_layout(mip_levels, cursor);
        }
        result.failure = DdsFailure::None;
        result.info = { format, width, height, mip_levels, array_layers, cube, texture_format_srgb(format) };
        result.payload = bytes + payload_offset;
        result.payload_size = cursor - payload_offset;
        return result;
    }
    catch (const std::bad_alloc&)
    {
        return failure(DdsFailure::OutOfMemory, payload_offset);
    }
    catch (...)
    {
        return failure(DdsFailure::OutOfMemory, payload_offset);
    }
}

DdsParseResult parse_dds_file(
    std::span<const std::byte> file, std::vector<std::byte>& expanded) noexcept
{
    try
    {
        file = expand_dds_pixels(file, expanded);
    }
    catch (const std::bad_alloc&)
    {
        return failure(DdsFailure::OutOfMemory, 0);
    }
    return parse_dds(file.data(), file.size());
}

const char* dds_failure_string(DdsFailure reason) noexcept
{
    switch (reason)
    {
    case DdsFailure::None: return "none";
    case DdsFailure::NullInput: return "null input";
    case DdsFailure::TruncatedHeader: return "truncated header";
    case DdsFailure::InvalidMagic: return "invalid magic";
    case DdsFailure::InvalidHeader: return "invalid header";
    case DdsFailure::UnsupportedDimension: return "unsupported dimension";
    case DdsFailure::UnsupportedFormat: return "unsupported format";
    case DdsFailure::InvalidMipCount: return "invalid mip count";
    case DdsFailure::InvalidArraySize: return "invalid array size";
    case DdsFailure::SizeOverflow: return "size overflow";
    case DdsFailure::TruncatedPayload: return "truncated payload";
    case DdsFailure::OutOfMemory: return "out of memory";
    }
    return "unknown";
}
} // namespace xray::render::r5
