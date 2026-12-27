// Reads small copies of the records in shaders.xr.
#include "stdafx.h"

#include "Properties.h"
#include "R5MaterialRecipes.h"
#include "Layers/xrRender/blenders/Blender_CLSID.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

namespace r5_material_recipe_tests
{
using namespace xray::render::r5;

void Require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

void Property(CMemoryWriter& writer, u32 type, const char* name)
{
    writer.w_u32(type);
    writer.w_stringZ(name);
}
void Integer(CMemoryWriter& writer, const char* name, int value)
{
    Property(writer, xrPID_INTEGER, name);
    xrP_Integer property;
    property.value = value;
    property.min = 0;
    property.max = 255;
    writer.w(&property, sizeof(property));
}
void Bool(CMemoryWriter& writer, const char* name, bool value)
{
    Property(writer, xrPID_BOOL, name);
    xrP_BOOL property;
    property.value = value;
    writer.w(&property, sizeof(property));
}

struct Blender
{
    CLASS_ID type;
    const char* name;
    int priority = 1;
    bool strict_sorting = false;
    bool uses_alpha = false;
    // The alpha reference of a model, or whether a tree is static.
    int last = 0;
    u16 version = 1;
    // Bytes that are missing at the end.
    u32 missing = 0;
};

void Write(CMemoryWriter& library, u32 index, const Blender& blender)
{
    CMemoryWriter record;
    // CBlender_DESC.
    record.w(&blender.type, sizeof(blender.type));
    char text[128 + 32 + 4] = {};
    xr_strcpy(text, 128, blender.name);
    record.w(text, sizeof(text));
    record.w_u16(blender.version);
    record.w_u16(0);
    // IBlender::Save.
    Property(record, xrPID_MARKER, "General");
    Integer(record, "Priority", blender.priority);
    Bool(record, "Strict sorting", blender.strict_sorting);
    Property(record, xrPID_MARKER, "Base Texture");
    char name[64] = "$base0";
    Property(record, xrPID_TEXTURE, "Name");
    record.w(name, sizeof(name));
    Property(record, xrPID_MATRIX, "Transform");
    record.w(name, sizeof(name));
    Bool(record, "Use alpha-channel", blender.uses_alpha);
    if (blender.type == B_MODEL)
        Integer(record, "Alpha ref", blender.last);
    else
        Bool(record, "Object LOD", blender.last != 0);
    library.open_chunk(index);
    library.w(record.pointer(), record.size() - blender.missing);
    library.close_chunk();
}

R4MaterialRecipes Read(std::initializer_list<Blender> blenders, bool succeeds = true)
{
    CMemoryWriter library;
    u32 index = 0;
    for (const Blender& blender : blenders)
        Write(library, index++, blender);
    IReader reader(library.pointer(), static_cast<int>(library.size()));
    R4MaterialRecipes recipes;
    Require(read_r4_material_recipes(reader, recipes) == succeeds,
        succeeds ? "valid blenders were rejected" : "an invalid tree was accepted");
    return recipes;
}
} // namespace r5_material_recipe_tests

int R5MaterialRecipeTests(int, char**)
{
    using namespace r5_material_recipe_tests;
    using enum R4MaterialRecipe;
    Core._initialize("R5MaterialRecipeTests", nullptr, FALSE);

    R4MaterialRecipes recipes = Read({
        {.type = B_MODEL, .name = "cut", .uses_alpha = true, .last = 128},
        {.type = B_MODEL, .name = "solid", .last = 128},
        {.type = B_MODEL, .name = "faint", .uses_alpha = true, .last = 4},
        {.type = B_MODEL, .name = "sorted", .priority = 2, .strict_sorting = true,
            .uses_alpha = true, .last = 128},
        {.type = B_MODEL, .name = "first version", .uses_alpha = true, .last = 128, .version = 0},
        {.type = B_TREE, .name = "leaves", .uses_alpha = true},
        {.type = B_TREE, .name = "far", .last = 1},
    });
    Require(recipes.size() == 7, "a blender was lost");
    Require(recipes["cut"].recipe == AlphaTest, "a model with alpha must be cut");
    for (const char* name : {"solid", "faint", "sorted", "first version"})
        Require(recipes[name].recipe == Opaque, std::string(name) + " must not be cut");
    Require(recipes["sorted"].priority == 2 && recipes["cut"].priority == 1,
        "the priority was not read");
    Require(recipes["leaves"].recipe == TreeWindBlend && recipes["far"].recipe == TreeStatic,
        "the trees were not read");

    // One broken model must not take the others with it.
    recipes = Read({
        {.type = B_MODEL, .name = "broken", .uses_alpha = true, .last = 128, .missing = 20},
        {.type = B_MODEL, .name = "cut", .uses_alpha = true, .last = 128},
        {.type = B_TREE, .name = "leaves", .uses_alpha = true},
    });
    Require(recipes.size() == 3 && recipes["broken"].recipe == Opaque,
        "a model with an invalid record must be opaque");
    Require(recipes["cut"].recipe == AlphaTest && recipes["leaves"].recipe == TreeWindBlend,
        "an invalid record changed another blender");
    Require(Read({{.type = B_TREE, .name = "broken", .missing = 80}}, false).empty(),
        "an invalid library must be empty");
    return EXIT_SUCCESS;
}
