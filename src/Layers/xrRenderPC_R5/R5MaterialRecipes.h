#pragma once

#ifndef XR_MODULES
#include "R5DrawPacket.h"
#endif

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>

class IReader;

namespace xray::render::r5
{
// What R5 needs of a blender in shaders.xr.
struct R4MaterialRecipeData
{
    R4MaterialRecipe recipe = R4MaterialRecipe::Opaque;
    std::string detail_texture;
    std::array<std::string, 4> terrain_layers;
    // IBlender priority; 2 and 3 select the R4 forward pass.
    std::int32_t priority = 1;
    // The shader can use steep parallax, IBlender::canUseSteepParallax.
    bool steep_parallax = false;
};

using R4MaterialRecipes = std::unordered_map<std::string, R4MaterialRecipeData>;

// The chunk of shaders.xr with the blenders. A model with an invalid record
// becomes opaque; for trees and terrain nothing sensible would remain.
bool read_r4_material_recipes(IReader& blenders, R4MaterialRecipes& recipes) noexcept;

bool load_r4_material_recipes(R4MaterialRecipes& recipes) noexcept;
} // namespace xray::render::r5
