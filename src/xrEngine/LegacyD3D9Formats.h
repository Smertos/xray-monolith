#pragma once

// X-Ray stores several renderer-neutral asset formats using the original D3D9
// numeric ABI.  Native renderers need those wire-format declarations to read
// existing game archives, but they must not depend on the D3D9 runtime.

#include <cstdint>

struct D3DVERTEXELEMENT9
{
    std::uint16_t Stream;
    std::uint16_t Offset;
    std::uint8_t Type;
    std::uint8_t Method;
    std::uint8_t Usage;
    std::uint8_t UsageIndex;
};
static_assert(sizeof(D3DVERTEXELEMENT9) == 8);

enum : std::uint8_t
{
    D3DDECLTYPE_FLOAT1 = 0,
    D3DDECLTYPE_FLOAT2 = 1,
    D3DDECLTYPE_FLOAT3 = 2,
    D3DDECLTYPE_FLOAT4 = 3,
    D3DDECLTYPE_D3DCOLOR = 4,
    D3DDECLTYPE_UBYTE4 = 5,
    D3DDECLTYPE_SHORT2 = 6,
    D3DDECLTYPE_SHORT4 = 7,
    D3DDECLTYPE_UBYTE4N = 8,
    D3DDECLTYPE_SHORT2N = 9,
    D3DDECLTYPE_SHORT4N = 10,
    D3DDECLTYPE_USHORT2N = 11,
    D3DDECLTYPE_USHORT4N = 12,
    D3DDECLTYPE_UDEC3 = 13,
    D3DDECLTYPE_DEC3N = 14,
    D3DDECLTYPE_FLOAT16_2 = 15,
    D3DDECLTYPE_FLOAT16_4 = 16,
    D3DDECLTYPE_UNUSED = 17,
};

enum : std::uint8_t
{
    D3DDECLMETHOD_DEFAULT = 0,
};

enum : std::uint8_t
{
    D3DDECLUSAGE_POSITION = 0,
    D3DDECLUSAGE_BLENDWEIGHT = 1,
    D3DDECLUSAGE_BLENDINDICES = 2,
    D3DDECLUSAGE_NORMAL = 3,
    D3DDECLUSAGE_PSIZE = 4,
    D3DDECLUSAGE_TEXCOORD = 5,
    D3DDECLUSAGE_TANGENT = 6,
    D3DDECLUSAGE_BINORMAL = 7,
};

#define D3DDECL_END() D3DVERTEXELEMENT9{0xff, 0, D3DDECLTYPE_UNUSED, 0, 0, 0}

inline constexpr std::uint32_t MAXD3DDECLLENGTH = 64;

inline constexpr std::uint32_t D3DFVF_POSITION_MASK = 0x400eu;
inline constexpr std::uint32_t D3DFVF_XYZ = 0x0002u;
inline constexpr std::uint32_t D3DFVF_NORMAL = 0x0010u;
inline constexpr std::uint32_t D3DFVF_PSIZE = 0x0020u;
inline constexpr std::uint32_t D3DFVF_DIFFUSE = 0x0040u;
inline constexpr std::uint32_t D3DFVF_SPECULAR = 0x0080u;
inline constexpr std::uint32_t D3DFVF_TEXCOUNT_MASK = 0x0f00u;
inline constexpr std::uint32_t D3DFVF_TEXCOUNT_SHIFT = 8;
inline constexpr std::uint32_t D3DFVF_TEXTUREFORMAT1 = 3;
inline constexpr std::uint32_t D3DFVF_TEXTUREFORMAT2 = 0;
inline constexpr std::uint32_t D3DFVF_TEXTUREFORMAT3 = 1;
inline constexpr std::uint32_t D3DFVF_TEXTUREFORMAT4 = 2;

inline constexpr std::uint32_t D3DLIGHT_DIRECTIONAL = 3;

#define D3DCOLOR_ARGB(a, r, g, b) \
    ((std::uint32_t(std::uint8_t(a)) << 24) | (std::uint32_t(std::uint8_t(r)) << 16) | \
        (std::uint32_t(std::uint8_t(g)) << 8) | std::uint32_t(std::uint8_t(b)))
#define D3DCOLOR_RGBA(r, g, b, a) D3DCOLOR_ARGB(a, r, g, b)
#define D3DCOLOR_XRGB(r, g, b) D3DCOLOR_ARGB(0xff, r, g, b)
