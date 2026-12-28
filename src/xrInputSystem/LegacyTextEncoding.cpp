#ifdef XR_MODULES
#include "xrPrelude.h"
import std.compat;
import xr.engine.pure2;
#endif
#ifndef XR_MODULES
#include "LegacyTextEncoding.h"
#endif

#include <cstdint>
#include <utility>

namespace xray
{
namespace input
{
namespace
{
bool decode_one(std::string_view input, std::size_t& offset, std::uint32_t& codepoint)
{
    auto const first = static_cast<unsigned char>(input[offset++]);
    if (first < 0x80)
    {
        codepoint = first;
        return true;
    }

    int continuation_count = 0;
    std::uint32_t minimum = 0;
    if ((first & 0xe0) == 0xc0) { continuation_count = 1; codepoint = first & 0x1f; minimum = 0x80; }
    else if ((first & 0xf0) == 0xe0) { continuation_count = 2; codepoint = first & 0x0f; minimum = 0x800; }
    else if ((first & 0xf8) == 0xf0) { continuation_count = 3; codepoint = first & 0x07; minimum = 0x10000; }
    else return false;

    if (offset + continuation_count > input.size())
        return false;
    for (int i = 0; i < continuation_count; ++i)
    {
        auto const next = static_cast<unsigned char>(input[offset++]);
        if ((next & 0xc0) != 0x80)
            return false;
        codepoint = (codepoint << 6) | (next & 0x3f);
    }
    return codepoint >= minimum && codepoint <= 0x10ffff &&
        !(codepoint >= 0xd800 && codepoint <= 0xdfff);
}

bool encode_cp1251(std::uint32_t cp, char& encoded)
{
    if (cp > 0 && cp < 0x80) { encoded = static_cast<char>(cp); return true; }
    if (cp >= 0x0410 && cp <= 0x044f) { encoded = static_cast<char>(0xc0 + cp - 0x0410); return true; }

    struct Pair { std::uint32_t codepoint; unsigned char byte; };
    static constexpr Pair pairs[] = {
        {0x0402,0x80},{0x0403,0x81},{0x201a,0x82},{0x0453,0x83},{0x201e,0x84},{0x2026,0x85},
        {0x2020,0x86},{0x2021,0x87},{0x20ac,0x88},{0x2030,0x89},{0x0409,0x8a},{0x2039,0x8b},
        {0x040a,0x8c},{0x040c,0x8d},{0x040b,0x8e},{0x040f,0x8f},{0x0452,0x90},{0x2018,0x91},
        {0x2019,0x92},{0x201c,0x93},{0x201d,0x94},{0x2022,0x95},{0x2013,0x96},{0x2014,0x97},
        {0x2122,0x99},{0x0459,0x9a},{0x203a,0x9b},{0x045a,0x9c},{0x045c,0x9d},{0x045b,0x9e},
        {0x045f,0x9f},{0x00a0,0xa0},{0x040e,0xa1},{0x045e,0xa2},{0x0408,0xa3},{0x00a4,0xa4},
        {0x0490,0xa5},{0x00a6,0xa6},{0x00a7,0xa7},{0x0401,0xa8},{0x00a9,0xa9},{0x0404,0xaa},
        {0x00ab,0xab},{0x00ac,0xac},{0x00ad,0xad},{0x00ae,0xae},{0x0407,0xaf},{0x00b0,0xb0},
        {0x00b1,0xb1},{0x0406,0xb2},{0x0456,0xb3},{0x0491,0xb4},{0x00b5,0xb5},{0x00b6,0xb6},
        {0x00b7,0xb7},{0x0451,0xb8},{0x2116,0xb9},{0x0454,0xba},{0x00bb,0xbb},{0x0458,0xbc},
        {0x0405,0xbd},{0x0455,0xbe},{0x0457,0xbf},
    };
    for (Pair const& pair : pairs)
    {
        if (pair.codepoint == cp) { encoded = static_cast<char>(pair.byte); return true; }
    }
    return false;
}
} // namespace

bool utf8_to_cp1251(std::string_view utf8, std::string& output)
{
    std::string converted;
    converted.reserve(utf8.size());
    for (std::size_t offset = 0; offset < utf8.size();)
    {
        std::uint32_t codepoint = 0;
        char byte = 0;
        if (!decode_one(utf8, offset, codepoint) || !encode_cp1251(codepoint, byte))
            return false;
        converted.push_back(byte);
    }
    output = std::move(converted);
    return true;
}
} // namespace input
} // namespace xray
