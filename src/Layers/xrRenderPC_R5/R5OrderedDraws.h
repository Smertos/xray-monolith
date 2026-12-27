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

// The variants of R4 water.ps. Mirrors the constants in environment/water.hlsl.
enum class R5WaterKind : std::uint32_t
{
    Regular,
    Ryaska,
    Studen,
    Underground,
};

// The R4 effects_water*.s scripts ignore the texture of the level.
constexpr std::string_view r5_water_texture(R5WaterKind kind) noexcept
{
    switch (kind)
    {
    case R5WaterKind::Regular: return "water\\water_water";
    case R5WaterKind::Studen: return "water\\water_studen";
    case R5WaterKind::Ryaska:
    case R5WaterKind::Underground: break;
    }
    return "water\\water_ryaska1";
}

constexpr std::optional<R5WaterKind> r5_water_kind(std::string_view shader) noexcept
{
    if (shader == "effects\\water")
        return R5WaterKind::Regular;
    if (shader == "effects\\waterryaska")
        return R5WaterKind::Ryaska;
    if (shader == "effects\\waterstuden")
        return R5WaterKind::Studen;
    if (shader == "effects\\waterunderground")
        return R5WaterKind::Underground;
    return std::nullopt;
}

// Draw flags of level geometry that an ordered stream owns, or 0.
constexpr std::uint32_t r5_level_draw_flags(std::string_view shader) noexcept
{
    if (const auto blend = r5_level_decal_blend(shader))
        return r5_ordered_draw_flags(R5OrderedStream::Wallmarks, *blend);
    if (const auto kind = r5_water_kind(shader))
    {
        return r5_ordered_draw_flags(R5OrderedStream::Water, {}) |
            (static_cast<std::uint32_t>(*kind) << R5GameplayDrawWaterShift);
    }
    return 0;
}

constexpr bool r5_is_water(std::uint32_t draw_flags) noexcept
{
    return r5_draw_stream(draw_flags) == R5OrderedStream::Water;
}

// R4 draws blenders of priority 2 and 3 after the G-buffer. As opaque geometry
// they would hide what is behind them. hud\p3d is the screen of the 3D PDA,
// which R5 draws as a flat surface.
constexpr bool r5_forward_only_shader(
    std::string_view shader, std::int32_t priority) noexcept
{
    return priority >= 2 && r5_level_draw_flags(shader) == 0 &&
        shader != "hud\\p3d";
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
    if (shader == "particles\\blend" || shader == "ufp_shaders\\ufp_blend")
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
