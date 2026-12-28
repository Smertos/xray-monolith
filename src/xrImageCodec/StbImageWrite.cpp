#ifdef XR_MODULES
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xrPrelude.h"
import std.compat;
import xr.engine.pure2;
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

#ifndef XR_MODULES
#include "StbImageWriteAdapter.h"
#endif

#include <cstddef>
#include <new>

namespace xray::image::detail
{
namespace
{
struct WriteContext
{
    std::vector<std::uint8_t>* output = nullptr;
    bool outOfMemory = false;
    bool failed = false;
};

void WriteBytes(void* contextPointer, void* data, int size) noexcept
{
    auto& context = *static_cast<WriteContext*>(contextPointer);
    if (context.outOfMemory || context.failed || data == nullptr || size <= 0)
        return;

    try
    {
        const auto* begin = static_cast<const std::uint8_t*>(data);
        context.output->insert(context.output->end(), begin, begin + static_cast<std::size_t>(size));
    }
    catch (const std::bad_alloc&)
    {
        context.outOfMemory = true;
    }
    catch (...)
    {
        context.failed = true;
    }
}

template <typename Encoder>
StbEncodeStatus EncodeWithCallback(std::vector<std::uint8_t>& output, Encoder&& encoder) noexcept
{
    output.clear();
    WriteContext context{&output};
    const int encoded = encoder(&context);
    if (context.outOfMemory)
    {
        output.clear();
        return StbEncodeStatus::OutOfMemory;
    }
    if (context.failed || encoded == 0 || output.empty())
    {
        output.clear();
        return StbEncodeStatus::EncodeFailed;
    }
    return StbEncodeStatus::Success;
}
} // namespace

StbEncodeStatus EncodeJpegWithStb(const std::uint8_t* rgb, int width, int height, int quality,
    std::vector<std::uint8_t>& output) noexcept
{
    return EncodeWithCallback(output, [=](WriteContext* context) {
        return stbi_write_jpg_to_func(WriteBytes, context, width, height, 3, rgb, quality);
    });
}

StbEncodeStatus EncodePngWithStb(const std::uint8_t* rgb, int width, int height, int strideBytes,
    std::vector<std::uint8_t>& output) noexcept
{
    return EncodeWithCallback(output, [=](WriteContext* context) {
        return stbi_write_png_to_func(WriteBytes, context, width, height, 3, rgb, strideBytes);
    });
}
} // namespace xray::image::detail
