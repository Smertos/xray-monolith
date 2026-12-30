#pragma once

#include "R5GameplayScene.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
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
    Faded, // particle_hard
    FadedAlpha, // particle_alphaonly
    SightDot, // models_lfo_light_dot_weapons
    Plain, // stub_default: the vertex color without fog
    PlainSky, // effects_sun: the same, only where nothing hides the sky
    PdaScreen, // pda_overlay
};

// How a surface fades with the cosine between its normal and the view. The
// comments name the R4 vertex shaders.
enum class R5Fade : std::uint32_t
{
    Facing, // model_distort_inv, model_def_lplanes
    Rim, // model_distort
    Ghost, // model_distort4ghost
    Glass, // model_distort4glass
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
    // Only the reflective kinds reflect, and only the others fade.
    R5Reflection reflection = R5Reflection::Environment;
    R5Fade fade = R5Fade::Facing;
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
    if (shader == "pda_overlay")
        return R5TransparentSurface{PdaScreen};
    if (shader == "models\\pautina")
        return R5TransparentSurface{Faded, R5DrawBlend::SourceColor, {}, R5Fade::Ghost};
    if (shader == "models\\xanomaly")
        return R5TransparentSurface{Faded, R5DrawBlend::Alpha, {}, R5Fade::Glass};
    if (shader == "models\\xdistort")
        return R5TransparentSurface{FadedAlpha, R5DrawBlend::Alpha, {}, R5Fade::Rim, false};
    if (shader == "models\\xdistortinv")
        return R5TransparentSurface{FadedAlpha, R5DrawBlend::Alpha, {}, R5Fade::Facing, false};
    if (shader == "models\\xdistortcolor")
        return R5TransparentSurface{Faded, R5DrawBlend::Alpha, {}, R5Fade::Rim, false};
    if (shader == "models\\xdistortcolorl")
        return R5TransparentSurface{Faded, R5DrawBlend::Alpha, {}, R5Fade::Rim};
    if (shader == "models\\xdistortcolorlinv")
        return R5TransparentSurface{Faded};
    // The second one is the dot of the ACOG and SUSAT scopes.
    if (shader == "models\\lightplanes" || shader == "models\\lfo_light_dot_weapons_old")
        return R5TransparentSurface{LightPlane, R5DrawBlend::AlphaAdd};
    if (shader == "effects\\lightplanes")
        return R5TransparentSurface{LightPlane, R5DrawBlend::AlphaAdd, {}, {}, false};
    if (shader == "def_shaders\\def_trans_v")
        return R5TransparentSurface{Level, R5DrawBlend::Alpha, {}, {}, false};
    if (shader == "def_shaders\\def_trans_v_tuchi")
        return R5TransparentSurface{Level};
    if (shader == "def_shaders\\def_trans")
        return R5TransparentSurface{LevelReflection};
    if (shader == "def_shaders\\def_refl_trans")
        return R5TransparentSurface{LevelReflection, R5DrawBlend::Alpha, R5Reflection::Cone};
    return std::nullopt;
}

// The shape of a surface in the distortion mask: "l_special" of the R4 scripts.
struct R5Distortion
{
    R5DrawBlend blend = R5DrawBlend::Alpha;
    R5Fade fade = R5Fade::Facing;
    // Empty: the texture of the surface.
    std::string_view texture = {};
};

constexpr std::optional<R5Distortion> r5_distortion(std::string_view shader) noexcept
{
    if (shader == "particles\\xdistort" || shader == "particles\\xadd")
        return R5Distortion{};
    if (shader == "models\\xwindows")
        return R5Distortion{R5DrawBlend::Alpha, R5Fade::Glass, "pfx\\pfx_dist_glass"};
    if (shader == "models\\xanomaly")
        return R5Distortion{R5DrawBlend::Alpha, R5Fade::Glass, "pfx\\pfx_dist_glass3"};
    if (shader == "models\\xmonolith")
        return R5Distortion{R5DrawBlend::Alpha, R5Fade::Glass, "pfx\\pfx_dist_glass4"};
    if (shader == "models\\pautina")
        return R5Distortion{R5DrawBlend::Alpha, R5Fade::Ghost, "pfx\\pfx_dist_glass"};
    if (shader == "models\\xdistort" || shader == "models\\xdistortcolor")
        return R5Distortion{R5DrawBlend::SourceColor, R5Fade::Rim};
    if (shader == "models\\xdistortinv")
        return R5Distortion{R5DrawBlend::SourceColor, R5Fade::Facing};
    if (shader == "models\\xdistortcolorl" || shader == "models\\xdistortcolorlinv")
        return R5Distortion{R5DrawBlend::Alpha, R5Fade::Rim};
    return std::nullopt;
}

constexpr std::uint32_t r5_distortion_flags(
    const R5Distortion& distortion, R5TransparentKind kind) noexcept
{
    return r5_ordered_draw_flags(R5OrderedStream::Distortion, distortion.blend) |
        (static_cast<std::uint32_t>(kind) << R5GameplayDrawKindShift) |
        (static_cast<std::uint32_t>(distortion.fade) << R5GameplayDrawVariantShift);
}

constexpr R5TransparentKind r5_transparent_kind(std::uint32_t draw_flags) noexcept
{
    return static_cast<R5TransparentKind>((draw_flags >> R5GameplayDrawKindShift) & 15U);
}

// Nothing else reads the image of gameplay_pda. The interface clears it before its own use.
inline bool r5_shows_pda(std::span<const R5SceneDraw> draws) noexcept
{
    const R5DrawRange range = r5_stream_draws(draws, R5OrderedStream::Transparent);
    return std::ranges::any_of(draws.subspan(range.first, range.end - range.first),
        [](const R5SceneDraw& draw) {
            return r5_transparent_kind(draw.flags) == R5TransparentKind::PdaScreen; });
}

constexpr R5Reflection r5_reflection(std::uint32_t draw_flags) noexcept
{
    const R5TransparentKind kind = r5_transparent_kind(draw_flags);
    return kind == R5TransparentKind::ModelReflection ||
            kind == R5TransparentKind::LevelReflection ?
        static_cast<R5Reflection>((draw_flags >> R5GameplayDrawVariantShift) & 3U) :
        R5Reflection::Environment;
}

// Whether a draw needs the baked light that only level geometry has.
constexpr bool r5_needs_baked_light(std::uint32_t draw_flags) noexcept
{
    const R5TransparentKind kind = r5_transparent_kind(draw_flags);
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
            ((static_cast<std::uint32_t>(surface->reflection) |
                 static_cast<std::uint32_t>(surface->fade)) << R5GameplayDrawVariantShift) |
            (surface->sorted ? R5GameplayDrawSorted : 0U);
    }
    return 0;
}

// What a surface is, for the choice of what to show while its texture loads.
struct R5SurfacePlace
{
    // The hands and the weapon of the player.
    bool hud = false;
    // Terrain, buildings, and trees, but no object.
    bool level = false;
    // Its alpha cuts out a shape. The placeholder would fill it.
    bool cutout = false;
    // It is drawn over another surface.
    bool ordered = false;
};

// A surface normally stays out of the picture, with its shadow, until its texture
// has arrived. These may not leave a gap, so they show the placeholder instead: a
// weapon would vanish from the hands, and the sky would shine through a wall.
constexpr bool r5_keeps_its_place(const R5SurfacePlace& surface) noexcept
{
    return !surface.ordered && (surface.hud || (surface.level && !surface.cutout));
}

constexpr bool r5_is_water(std::uint32_t draw_flags) noexcept
{
    return r5_draw_stream(draw_flags) == R5OrderedStream::Water;
}

// The surfaces that glow: screens, and the glass of lamps. Their scripts (models_selflight*.s)
// have no element for shadow maps, so in R4 they stop neither light nor rain. The other parts
// of the same model do.
constexpr std::optional<R4EmissiveRecipe> r4_emissive_recipe(std::string_view shader) noexcept
{
    if (shader == "models\\selflight")
        return R4EmissiveRecipe::Constant;
    if (shader == "models\\selflight_det")
        return R4EmissiveRecipe::Pda;
    if (shader == "models\\selflightl")
        return R4EmissiveRecipe::Luma;
    return std::nullopt;
}

// R4 does not show these in the world, and R5 leaves them out.
// glass and def_add: their blender is made for sprites on the screen, and takes the
// positions of a model for pixels.
// selflight, the bulb of a lamp in the level: selflight.s replaces its blender. It keeps the
// picture (blend zero, one), does not touch the depth, and has no element for shadow maps.
// The bulb that shines is an object in the same place, with models\selflight.
constexpr bool r4_shows_nothing(std::string_view shader) noexcept
{
    return shader == "glass" || shader == "def_shaders\\def_add" || shader == "selflight";
}

// R4 draws blenders of priority 2 and 3 after the G-buffer. As opaque geometry
// they would hide what is behind them. hud\p3d, the display of the dosimeter,
// stays opaque.
constexpr bool r5_forward_only_shader(
    std::string_view shader, std::int32_t priority) noexcept
{
    return r4_shows_nothing(shader) ||
        (priority >= 2 && r5_ordered_shader_flags(shader) == 0 && shader != "hud\\p3d");
}

// Whether CBlender_deffer_model of R4 cuts the texture of a model at def_aref.
// With strict sorting or a low reference it blends the model instead.
constexpr bool r4_cuts_model(
    bool uses_alpha, std::int32_t reference, bool strict_sorting) noexcept
{
    return uses_alpha && reference >= 16 && !strict_sorting;
}

struct R5ParticleBlend
{
    R5DrawBlend blend = R5DrawBlend::Alpha;
    bool sorted = false;
};

// Blend state and strict sorting of the R4 particle shaders in shaders.xr.
// particles\set writes the G-buffer and particles\xdistort only the distortion
// mask, so neither blends into the scene. particles\xblend names an R4 blender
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
