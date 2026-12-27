#pragma once

#include "R5GameplayScene.h"

#include <array>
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
    // R4 src_color, inv_src_alpha.
    SourceColor,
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

// How effects/transparent.hlsl shades a draw of the transparent stream. The
// comments name the R4 pixel shaders.
enum class R5TransparentKind : std::uint32_t
{
    Particle, // particle
    Model, // model_def_lq
    ModelReflection, // model_env_lq
    // Level geometry stores its baked light in the vertices or in a lightmap.
    Level, // vert
    LevelReflection, // lmape
    LightPlane, // base_lplanes
    Web, // particle_hard with model_distort4ghost.vs
    SightDot, // models_lfo_light_dot_weapons
};

// The cube that an R4 blender or script names as s_env.
enum class R5Reflection : std::uint32_t
{
    Environment, // $user$env_s0
    Weapon,
    Window,
    Cone,
};

inline constexpr std::array<std::string_view, 3> R5ReflectionTextures = {
    "sky\\sky_cube_weapons", "sky\\sky_5_cube", "sky\\sky_cube_cone"};

struct R5TransparentSurface
{
    R5TransparentKind kind = R5TransparentKind::Model;
    R5DrawBlend blend = R5DrawBlend::Alpha;
    R5Reflection reflection = R5Reflection::Environment;
    // R4 "strict sorting".
    bool sorted = true;
};

// The forward surfaces that R4 blends over the finished scene.
constexpr std::optional<R5TransparentSurface> r5_transparent_surface(
    std::string_view shader) noexcept
{
    using enum R5TransparentKind;
    if (shader == "models\\window" || shader == "xwindow")
        return R5TransparentSurface{ModelReflection, R5DrawBlend::Alpha, R5Reflection::Weapon};
    if (shader == "models\\xwindows" || shader == "models\\xmonolith")
        return R5TransparentSurface{ModelReflection, R5DrawBlend::Alpha, R5Reflection::Window};
    if (shader == "models\\transparent" || shader == "models\\lfo_glass_lens_weapons" ||
        shader == "models\\lfo_black_soft_lens_weapons")
    {
        return R5TransparentSurface{Model};
    }
    if (shader == "models\\lfo_light_dot_weapons")
        return R5TransparentSurface{SightDot};
    if (shader == "models\\pautina")
        return R5TransparentSurface{Web, R5DrawBlend::SourceColor};
    if (shader == "models\\lightplanes")
        return R5TransparentSurface{LightPlane, R5DrawBlend::AlphaAdd};
    if (shader == "effects\\lightplanes")
        return R5TransparentSurface{LightPlane, R5DrawBlend::AlphaAdd, {}, false};
    if (shader == "def_shaders\\def_trans_v")
        return R5TransparentSurface{Level, R5DrawBlend::Alpha, {}, false};
    if (shader == "def_shaders\\def_trans_v_tuchi")
        return R5TransparentSurface{Level};
    if (shader == "def_shaders\\def_trans")
        return R5TransparentSurface{LevelReflection};
    if (shader == "def_shaders\\def_refl_trans")
        return R5TransparentSurface{LevelReflection, R5DrawBlend::Alpha, R5Reflection::Cone};
    return std::nullopt;
}

constexpr R5Reflection r5_reflection(std::uint32_t draw_flags) noexcept
{
    return static_cast<R5Reflection>((draw_flags >> R5GameplayDrawReflectionShift) & 3U);
}

// Whether a draw needs the baked light that only level geometry has.
constexpr bool r5_needs_baked_light(std::uint32_t draw_flags) noexcept
{
    const auto kind =
        static_cast<R5TransparentKind>((draw_flags >> R5GameplayDrawKindShift) & 15U);
    return r5_draw_stream(draw_flags) == R5OrderedStream::Transparent &&
        (kind == R5TransparentKind::Level || kind == R5TransparentKind::LevelReflection);
}

// Draw flags of a shader that an ordered stream owns, or 0.
constexpr std::uint32_t r5_ordered_shader_flags(std::string_view shader) noexcept
{
    if (const auto blend = r5_level_decal_blend(shader))
        return r5_ordered_draw_flags(R5OrderedStream::Wallmarks, *blend);
    if (const auto kind = r5_water_kind(shader))
    {
        return r5_ordered_draw_flags(R5OrderedStream::Water, {}) |
            (static_cast<std::uint32_t>(*kind) << R5GameplayDrawKindShift);
    }
    if (const auto surface = r5_transparent_surface(shader))
    {
        return r5_ordered_draw_flags(R5OrderedStream::Transparent, surface->blend) |
            (static_cast<std::uint32_t>(surface->kind) << R5GameplayDrawKindShift) |
            (static_cast<std::uint32_t>(surface->reflection) << R5GameplayDrawReflectionShift) |
            (surface->sorted ? R5GameplayDrawSorted : 0U);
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
    return priority >= 2 && r5_ordered_shader_flags(shader) == 0 &&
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
