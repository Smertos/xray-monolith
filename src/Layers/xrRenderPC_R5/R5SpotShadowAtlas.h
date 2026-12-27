#pragma once

#include "R5GameplayScene.h"
#include "R5LightWorld.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace xray::render::r5
{
inline constexpr std::uint32_t R5SpotShadowAtlasExtent = 2048;
inline constexpr std::uint32_t R5SpotShadowOptimalSize = 768;
inline constexpr std::uint32_t R5SpotShadowInitialSize = 1536;

struct SpotShadowSizeSettings
{
    float quality = 1.f;
    std::uint32_t minimum = 256;
    std::uint32_t maximum = 1536;
};

std::uint32_t r4_spot_shadow_size(const FrameLight& light,
    const float camera_position[3], const SpotShadowSizeSettings& settings,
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

// R4 fills as many pages as the lights need, one after the other. R5 samples
// all shadow maps in one pass, so its pages must exist together. Shrinks all
// tiles by the same factor until they fit into the pages.
inline constexpr std::uint32_t R5SpotShadowPageCount = 2;
inline constexpr std::uint32_t R5SpotShadowSmallestSize = 128;
bool fit_r5_spot_shadow_tiles(std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles) noexcept;

// R4 light::export_ splits a shadowed point light into six views of 90 degrees,
// in the order +X, -X, +Y, -Y, +Z, -Z. Their identities are identity * 8 + 1
// to + 6, so that identity * 8 stays free for a spot light.
std::array<FrameLight, 6> r4_point_shadow_faces(const FrameLight& light) noexcept;

// How a spot light or a face looks at the world: compute_xf_spot of R4.
struct R5SpotProjection
{
    // Row-major, for mul(matrix, float4(world_position, 1)); y points up.
    std::array<float, 16> view_projection = {};
    std::array<float, 3> axis = {};
    // Width of the view at a distance of one metre.
    float width_per_metre = 0.f;
};
R5SpotProjection r4_spot_projection(const FrameLight& light) noexcept;

// The GPU view of a spot light. A light without a shadow map has no tile.
R5GpuLocalShadowRecord r5_local_shadow_record(
    const R5SpotProjection& projection, const SpotShadowTile* tile) noexcept;
} // namespace xray::render::r5
