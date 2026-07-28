#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace xray::render::r5
{
inline constexpr std::uint32_t R5SpotShadowAtlasExtent = 2048;
inline constexpr std::uint32_t R5SpotShadowOptimalSize = 768;
inline constexpr std::uint32_t R5SpotShadowInitialSize = 1536;

struct SpotShadowSizeInput
{
    float camera_position[3] = {};
    float light_position[3] = {};
    float light_direction[3] = {0.f, -1.f, 0.f};
    float color[3] = {1.f, 1.f, 1.f};
    float range = 8.f;
    float cone = 1.0471975512f;
};

struct SpotShadowSizeSettings
{
    float quality = 1.f;
    std::uint32_t minimum = 256;
    std::uint32_t maximum = 1536;
};

std::uint32_t r4_spot_shadow_size(const SpotShadowSizeInput& input,
    const SpotShadowSizeSettings& settings,
    std::uint32_t cached_size = R5SpotShadowInitialSize) noexcept;

struct SpotShadowTileRequest
{
    std::uint64_t light_identity = 0;
    std::uint32_t size = 0;
};

struct SpotShadowTile
{
    std::uint64_t light_identity = 0;
    std::uint32_t page = 0;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t size = 0;
};

bool pack_r4_spot_shadow_tiles(
    std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles,
    std::uint32_t& page_count) noexcept;
} // namespace xray::render::r5
