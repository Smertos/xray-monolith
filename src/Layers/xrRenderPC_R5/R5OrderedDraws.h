#pragma once

#include "R5GameplayScene.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace xray::render::r5
{
// How an ordered draw combines with the scene. Mirrors r5_blend_output in
// common/forward_blend.hlsl.
enum class R5DrawBlend : std::uint32_t
{
    Alpha,
    Add,
    AlphaAdd,
    Multiply,
    // R4 dest_color, src_color.
    Multiply2x,
    Replace,
};

constexpr std::uint32_t r5_ordered_draw_flags(
    R5OrderedStream stream, R5DrawBlend blend) noexcept
{
    return (static_cast<std::uint32_t>(stream) << R5GameplayDrawStreamShift) |
        (static_cast<std::uint32_t>(blend) << R5GameplayDrawBlendShift);
}

struct R5OrderedDrawKey
{
    bool hud = false;
    // R4 "strict sorting".
    bool sorted = false;
    float distance_squared = 0.f;
};

// R4 draws the world before the HUD, and draws without strict sorting before
// the sorted ones. R4 leaves the former in state order; here all draws go from
// far to near.
constexpr bool r5_draws_before(
    const R5OrderedDrawKey& left, const R5OrderedDrawKey& right) noexcept
{
    if (left.hud != right.hud)
        return right.hud;
    if (left.sorted != right.sorted)
        return right.sorted;
    return left.distance_squared > right.distance_squared;
}

// Level geometry that R4 marks with "wmark" and blends into the albedo.
constexpr std::optional<R5DrawBlend> r5_level_decal_blend(
    std::string_view shader) noexcept
{
    if (shader == "effects\\wallmarkblend")
        return R5DrawBlend::Alpha;
    if (shader == "effects\\wallmarkmult")
        return R5DrawBlend::Multiply2x;
    if (shader == "effects\\wallmarkset")
        return R5DrawBlend::Replace;
    return std::nullopt;
}

struct R5ParticleBlend
{
    R5DrawBlend blend = R5DrawBlend::Alpha;
    bool sorted = false;
};

// Blend state and strict sorting of the R4 particle shaders in shaders.xr.
// particles\set writes the G-buffer and particles\xdistort the distortion
// mask, so neither is an ordered draw. particles\xblend names an R4 blender
// that does not transform its vertices.
constexpr std::optional<R5ParticleBlend> r5_particle_blend(
    std::string_view shader) noexcept
{
    if (shader == "particles\\blend")
        return R5ParticleBlend{R5DrawBlend::Alpha, true};
    if (shader == "particles\\add" || shader == "particles\\xadd")
        return R5ParticleBlend{R5DrawBlend::Add, false};
    if (shader == "particles\\alpha_add")
        return R5ParticleBlend{R5DrawBlend::AlphaAdd, false};
    if (shader == "particles\\dark")
        return R5ParticleBlend{R5DrawBlend::Multiply, false};
    return std::nullopt;
}
} // namespace xray::render::r5
