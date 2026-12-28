#pragma once

#ifndef XR_MODULES
#include <vulkan/vulkan.h>
#endif

#include <array>
#include <cstdint>

namespace xray::render::r5
{
struct R5SurfaceContract
{
    VkFormat position_normal_material_format = VK_FORMAT_R16G16B16A16_SFLOAT;
    VkFormat albedo_gloss_format = VK_FORMAT_R8G8B8A8_UNORM;
    VkFormat depth_coverage_format = VK_FORMAT_D24_UNORM_S8_UINT;
    float depth_clear = 1.0f;
    std::uint32_t stencil_clear = 0;
    std::uint32_t geometry_stencil_reference = 0x01;
    std::uint32_t geometry_stencil_compare_mask = 0xff;
    std::uint32_t geometry_stencil_write_mask = 0x7f;
};

struct R5PackedSurface
{
    std::array<float, 4> position_normal_material = {};
    std::array<float, 4> albedo_gloss = {};
};

struct R5DecodedSurface
{
    std::array<float, 3> view_position = {};
    std::array<float, 3> normal = {};
    std::array<float, 3> albedo = {};
    float material = 0.0f;
    float hemi = 0.0f;
    float gloss = 0.0f;
};

constexpr R5SurfaceContract r5_r4_surface_contract() noexcept
{
    return {};
}

std::array<float, 2> r5_pack_surface_normal(const std::array<float, 3>& normal) noexcept;
std::array<float, 3> r5_unpack_surface_normal(const std::array<float, 2>& packed) noexcept;
std::uint32_t r5_pack_surface_hemi_material_bits(float hemi, float material) noexcept;
float r5_unpack_surface_hemi(std::uint32_t packed) noexcept;
float r5_unpack_surface_material(std::uint32_t packed) noexcept;
R5PackedSurface r5_pack_surface(const std::array<float, 3>& normal, float view_depth,
                                float hemi, float material,
                                const std::array<float, 3>& albedo, float gloss) noexcept;
R5DecodedSurface r5_decode_surface(const R5PackedSurface& packed,
                                   const std::array<float, 2>& position_decompression) noexcept;
} // namespace xray::render::r5
