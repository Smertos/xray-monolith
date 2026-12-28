#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.cpu_pipe;
import xr.r52;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5MaterialRecipes.h"

#include "../../xrEngine/Properties.h"
#endif
#include "../xrRender/blenders/Blender_CLSID.h"
#ifndef XR_MODULES
#include "R5OrderedDraws.h"
#endif

namespace xray::render::r5
{
namespace
{
#pragma pack(push, 4)
struct R4BlenderDescription
{
    CLASS_ID class_id = {};
    char name[128] = {};
    char computer[32] = {};
    u32 time = 0;
    u16 version = 0;
};
#pragma pack(pop)

static_assert(sizeof(R4BlenderDescription) == 176,
    "R5 must read the exact R4 CBlender_DESC archive ABI");


bool read_r4_property(IReader& reader, u32 expected_type, void* data = nullptr,
    std::size_t size = 0)
{
    if (reader.elapsed() < static_cast<int>(sizeof(u32)))
        return false;
    const u32 type = reader.r_u32();
    xr_string name;
    reader.r_stringZ(name);
    if (type != expected_type || reader.elapsed() < static_cast<int>(size))
        return false;
    if (data && size != 0)
        reader.r(data, size);
    return true;
}

bool read_r4_terrain_recipe(IReader& record, u16 version, R4MaterialRecipeData& recipe)
{
    if (version < 3)
        return false;
    xrP_Integer priority;
    xrP_BOOL strict_sorting;
    string64 base_texture = {};
    string64 base_transform = {};
    string64 detail_texture = {};
    string64 detail_transform = {};
    std::array<std::array<char, 64>, 4> layers = {};
    if (!read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_INTEGER, &priority, sizeof(priority)) ||
        !read_r4_property(record, xrPID_BOOL, &strict_sorting, sizeof(strict_sorting)) ||
        !read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_TEXTURE, base_texture, sizeof(base_texture)) ||
        !read_r4_property(record, xrPID_MATRIX, base_transform, sizeof(base_transform)) ||
        !read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_TEXTURE, detail_texture, sizeof(detail_texture)) ||
        !read_r4_property(record, xrPID_MATRIX, detail_transform, sizeof(detail_transform)))
    {
        return false;
    }
    for (auto& layer : layers)
    {
        if (!read_r4_property(record, xrPID_TEXTURE, layer.data(), layer.size()))
            return false;
        layer.back() = '\0';
    }
    detail_texture[sizeof(detail_texture) - 1] = '\0';
    recipe.recipe = R4MaterialRecipe::Terrain;
    recipe.detail_texture = detail_texture;
    for (std::size_t index = 0; index < layers.size(); ++index)
        recipe.terrain_layers[index] = layers[index].data();
    return true;
}

// The properties that the tree and the model blender of R4 have in common.
struct R4SurfaceProperties
{
    bool strict_sorting = false;
    bool uses_alpha = false;
};

bool read_r4_surface_properties(IReader& record, R4SurfaceProperties& properties)
{
    xrP_Integer priority;
    xrP_BOOL strict_sorting;
    string64 base_texture = {};
    string64 base_transform = {};
    xrP_BOOL uses_alpha;
    if (!read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_INTEGER, &priority, sizeof(priority)) ||
        !read_r4_property(record, xrPID_BOOL, &strict_sorting, sizeof(strict_sorting)) ||
        !read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_TEXTURE, base_texture, sizeof(base_texture)) ||
        !read_r4_property(record, xrPID_MATRIX, base_transform, sizeof(base_transform)) ||
        !read_r4_property(record, xrPID_BOOL, &uses_alpha, sizeof(uses_alpha)))
    {
        return false;
    }
    properties = {strict_sorting.value != FALSE, uses_alpha.value != FALSE};
    return true;
}

bool read_r4_tree_recipe(IReader& record, u16 version, R4MaterialRecipeData& recipe)
{
    R4SurfaceProperties properties;
    xrP_BOOL object_lod;
    if (!read_r4_surface_properties(record, properties))
        return false;
    object_lod.value = FALSE;
    if (version >= 1 && !read_r4_property(record, xrPID_BOOL, &object_lod, sizeof(object_lod)))
        return false;
    recipe.recipe = object_lod.value ?
        (properties.uses_alpha ? R4MaterialRecipe::TreeStaticBlend : R4MaterialRecipe::TreeStatic) :
        (properties.uses_alpha ? R4MaterialRecipe::TreeWindBlend : R4MaterialRecipe::TreeWind);
    return true;
}

bool read_r4_model_recipe(IReader& record, u16 version, R4MaterialRecipeData& recipe)
{
    // The first version had no alpha.
    if (version == 0)
        return true;
    R4SurfaceProperties properties;
    xrP_Integer reference;
    if (!read_r4_surface_properties(record, properties) ||
        !read_r4_property(record, xrPID_INTEGER, &reference, sizeof(reference)))
    {
        return false;
    }
    if (r4_cuts_model(
            properties.uses_alpha, reference.value, properties.strict_sorting))
    {
        recipe.recipe = R4MaterialRecipe::AlphaTest;
    }
    return true;
}
} // namespace

bool read_r4_material_recipes(IReader& blenders, R4MaterialRecipes& recipes) noexcept
{
    recipes.clear();
    bool loaded = true;
    try
    {
        for (u32 index = 0;; ++index)
        {
            IReader* record = blenders.open_chunk(index);
            if (!record)
                break;
            if (record->length() < sizeof(R4BlenderDescription))
            {
                record->close();
                loaded = false;
                break;
            }
            R4BlenderDescription description;
            record->r(&description, sizeof(description));
            description.name[sizeof(description.name) - 1] = '\0';

            R4MaterialRecipeData recipe;
            xrP_Integer priority;
            if (read_r4_property(*record, xrPID_MARKER) &&
                read_r4_property(*record, xrPID_INTEGER, &priority, sizeof(priority)))
            {
                recipe.priority = priority.value;
            }
            record->seek(sizeof(description));
            recipe.steep_parallax = description.class_id == B_DEFAULT ||
                description.class_id == B_DEFAULT_AREF || description.class_id == B_VERT ||
                description.class_id == B_VERT_AREF;
            if (description.class_id == B_DEFAULT_AREF ||
                description.class_id == B_VERT_AREF ||
                description.class_id == B_DETAIL)
            {
                recipe.recipe = R4MaterialRecipe::AlphaTest;
            }
            else if (description.class_id == B_BmmD &&
                     !read_r4_terrain_recipe(*record, description.version, recipe))
                loaded = false;
            else if (description.class_id == B_TREE &&
                     !read_r4_tree_recipe(*record, description.version, recipe))
                loaded = false;
            else if (description.class_id == B_MODEL &&
                     !read_r4_model_recipe(*record, description.version, recipe))
            {
                Msg("! R5 draws as opaque '%s', for an invalid record in shaders.xr",
                    description.name);
            }
            record->close();
            if (!loaded)
                break;
            recipes.emplace(description.name, recipe);
        }
    }
    catch (...)
    {
        loaded = false;
    }
    if (!loaded)
        recipes.clear();
    return loaded;
}

bool load_r4_material_recipes(R4MaterialRecipes& recipes) noexcept
{
    recipes.clear();
    IReader* library = FS.r_open("$game_data$", "shaders.xr");
    if (!library)
        return false;
    IReader* blenders = library->open_chunk(2);
    const bool loaded = blenders && read_r4_material_recipes(*blenders, recipes);
    if (blenders)
        blenders->close();
    FS.r_close(library);
    return loaded;
}
} // namespace xray::render::r5
