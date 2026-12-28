#ifdef XR_MODULES
#include <math.h>
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.r5.pure3;
#endif
#ifndef XR_MODULES
#include "R5SurfaceContract.h"
#endif

#include <algorithm>
#include <bit>
#include <cmath>

namespace xray::render::r5
{
namespace
{
constexpr float Pi = 3.14159f;
constexpr float MaterialScale = 1.333333333f;
constexpr std::uint32_t UsableBit13 = 0x02000000u;
constexpr std::uint32_t UsableBit14 = 0x04000000u;
constexpr std::uint32_t UsableBit15 = 0x80000000u;
constexpr std::uint32_t MustBeSet = 0x40000000u;
} // namespace

std::array<float, 2> r5_pack_surface_normal(const std::array<float, 3>& normal) noexcept
{
    return {
        std::atan2(normal[1], normal[0]) / Pi,
        normal[2],
    };
}

std::array<float, 3> r5_unpack_surface_normal(const std::array<float, 2>& packed) noexcept
{
    const float angle = packed[0] * Pi;
    const float radius = std::sqrt(std::max(0.0f, 1.0f - packed[1] * packed[1]));
    return {
        std::cos(angle) * radius,
        std::sin(angle) * radius,
        packed[1],
    };
}

std::uint32_t r5_pack_surface_hemi_material_bits(float hemi, float material) noexcept
{
    const auto packed_material =
        static_cast<std::uint32_t>((material / MaterialScale) * 31.0f);
    std::uint32_t packed =
        MustBeSet +
        (static_cast<std::uint32_t>(std::clamp(hemi, 0.0f, 1.0f) * 255.9f) << 13u) +
        ((packed_material & 31u) << 21u);
    if ((packed & UsableBit13) == 0)
        packed |= UsableBit14;
    if ((packed_material & 16u) != 0)
        packed |= UsableBit15;
    return packed;
}

float r5_unpack_surface_hemi(std::uint32_t packed) noexcept
{
    return static_cast<float>((packed >> 13u) & 255u) * (1.0f / 254.8f);
}

float r5_unpack_surface_material(std::uint32_t packed) noexcept
{
    const std::uint32_t packed_material =
        ((packed >> 21u) & 15u) + ((packed & UsableBit15) == 0 ? 0u : 16u);
    return static_cast<float>(packed_material) * (1.0f / 31.0f) * MaterialScale;
}

R5PackedSurface r5_pack_surface(const std::array<float, 3>& normal, float view_depth,
                                float hemi, float material,
                                const std::array<float, 3>& albedo, float gloss) noexcept
{
    const std::array<float, 2> packed_normal = r5_pack_surface_normal(normal);
    return {
        .position_normal_material =
            {
                packed_normal[0],
                packed_normal[1],
                view_depth,
                std::bit_cast<float>(r5_pack_surface_hemi_material_bits(hemi, material)),
            },
        .albedo_gloss = {albedo[0], albedo[1], albedo[2], gloss},
    };
}

R5DecodedSurface r5_decode_surface(
    const R5PackedSurface& packed, const std::array<float, 2>& position_decompression) noexcept
{
    const float depth = packed.position_normal_material[2];
    const std::uint32_t hemi_material_bits =
        std::bit_cast<std::uint32_t>(packed.position_normal_material[3]);
    return {
        .view_position =
            {
                depth * position_decompression[0],
                depth * position_decompression[1],
                depth,
            },
        .normal =
            r5_unpack_surface_normal(
                {packed.position_normal_material[0], packed.position_normal_material[1]}),
        .albedo =
            {
                packed.albedo_gloss[0],
                packed.albedo_gloss[1],
                packed.albedo_gloss[2],
            },
        .material = r5_unpack_surface_material(hemi_material_bits),
        .hemi = r5_unpack_surface_hemi(hemi_material_bits),
        .gloss = packed.albedo_gloss[3],
    };
}
} // namespace xray::render::r5
