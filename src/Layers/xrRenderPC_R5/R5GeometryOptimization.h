#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>

namespace xray::render::r5
{
// r__optimize_static_geom, r__optimize_dynamic_geom, and r__optimize_shadow_geom.
struct R5GeometryOptimization
{
    int static_level = 2;
    int dynamic_level = 2;
    bool shadows = true;

    bool operator==(const R5GeometryOptimization&) const = default;
};

struct R5OptimizedGeometry
{
    // Of the bounding sphere.
    float volume = 0.f;
    // To the camera, as if the field of view had R4's 67 degrees.
    float distance = 0.f;
    bool is_static = false;
    // Trees and impostors have their own transitions, so only their shadows end.
    bool keeps_its_distance = false;
};

// Who needs a piece of geometry. A part never has more than what it belongs to.
struct R5GeometryUse
{
    bool camera = true;
    bool shadows = true;
    // Whether the shadows are also those of the sun and what stops the rain, or of lamps only.
    bool sun = true;

    constexpr void limit(const R5GeometryUse& other) noexcept
    {
        camera = camera && other.camera;
        shadows = shadows && other.shadows;
        sun = sun && other.sun;
    }
    bool operator==(const R5GeometryUse&) const = default;
};

// How far away geometry is still needed.
struct R5GeometryReach
{
    float camera = std::numeric_limits<float>::infinity();
    float shadows = std::numeric_limits<float>::infinity();

    constexpr R5GeometryUse at(float distance) const noexcept
    {
        return {!(distance > camera), !(distance > shadows)};
    }
};

// R4 IsValuableToRender: small geometry disappears first. The higher the level,
// the earlier.
constexpr float r5_geometry_reach(const R5GeometryOptimization& settings,
    const R5OptimizedGeometry& geometry, bool for_shadows) noexcept
{
    struct Tier
    {
        float volume;
        float distance;
    };
    using StaticTiers = std::array<Tier, 5>;
    using DynamicTiers = std::array<Tier, 3>;
    constexpr std::array<StaticTiers, 4> Static = {{
        {{{10, 150}, {100, 200}, {500, 250}, {2500, 350}, {7000, 400}}},
        {{{25, 50}, {200, 150}, {1000, 200}, {2500, 300}, {7000, 400}}},
        {{{50, 50}, {400, 150}, {1500, 200}, {5000, 300}, {20000, 350}}},
        {{{50, 35}, {500, 125}, {1750, 175}, {5250, 250}, {25000, 300}}},
    }};
    constexpr std::array<DynamicTiers, 4> Dynamic = {{
        {{{1, 80}, {3, 150}, {4000, 250}}},
        {{{1, 40}, {4, 100}, {4000, 200}}},
        {{{1.4f, 30}, {4, 80}, {4000, 150}}},
        {{{2, 30}, {8, 50}, {4000, 110}}},
    }};
    constexpr float everywhere = std::numeric_limits<float>::infinity();
    const auto reach = [&geometry](const auto& tiers) {
        float nearest = everywhere;
        for (const Tier& tier : tiers)
        {
            if (geometry.volume < tier.volume)
                nearest = std::min(nearest, tier.distance);
        }
        return nearest;
    };
    const int level = geometry.is_static ? settings.static_level : settings.dynamic_level;
    if (level < 1)
        return everywhere;
    if (for_shadows && settings.shadows)
    {
        // The end of the last sun shadow cascade.
        return std::min(geometry.volume < 50000 ? 160.f : everywhere, reach(Static[2]));
    }
    const auto row = static_cast<std::size_t>(std::min(level, 4) - 1);
    if (geometry.is_static)
        return geometry.keeps_its_distance ? everywhere : reach(Static[row]);
    return reach(Dynamic[row]);
}

constexpr bool r5_is_valuable(const R5GeometryOptimization& settings,
    const R5OptimizedGeometry& geometry, bool for_shadows) noexcept
{
    return !(geometry.distance > r5_geometry_reach(settings, geometry, for_shadows));
}

// Shadows have distances of their own, and these must not depend on whether the
// camera sees the geometry: otherwise they come and go when the player turns.
constexpr R5GeometryUse r5_geometry_use(
    const R5GeometryOptimization& settings, const R5OptimizedGeometry& geometry) noexcept
{
    return {r5_is_valuable(settings, geometry, false), r5_is_valuable(settings, geometry, true)};
}
} // namespace xray::render::r5
