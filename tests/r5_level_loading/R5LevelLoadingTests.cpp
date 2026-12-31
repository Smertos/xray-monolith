// Loads levels through level_Load on a real Vulkan driver. A software driver such as
// lavapipe is sufficient. Exits with 77 (skipped) when there is none, and under
// Wine, which has no headless surfaces.
//
// Without arguments the test writes a small level with many defects. To check the
// levels of a game, name its fsgame.ltx and the levels, and start the program in
// the folder of that file:
//   xray_engine_tests R5LevelLoadingTests fsgame.ltx l01_escape l07_military
#include "StdAfx.h"

#include "Fmesh.h"
#include "Platform/SdlPlatformRuntime.h"
#include "R5CaptureWriter.h"
#include "R5Occlusion.h"
#include "R5Portals.h"
#include "R5TestGame.h"
#include "R5RenderDeviceRender.h"
#include "R5RenderInterface.h"
#include "R5SkeletalVisual.h"
#include "R5UIShader.h"
#include "../../src/Layers/xrRender/xrRender_console.h"
#include "xrCDB/ISpatial.h"
#include "Layers/xrRender/DetailManager.h"
#include "GameMtlLib.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "Properties.h"
#include "Stats.h"
#include "xrLevel.h"
#include "../r5_model_lifetime/R5TestModel.h"

#include <SDL3/SDL_hints.h>
#include <volk.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <random>
#include <map>
#include <string>
#include <thread>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

extern int ps_r5_one_leaf_copy;

namespace r5_level_loading_tests
{
using namespace r5_test_game;

std::vector<std::string> warnings;
std::vector<std::string> texture_reports;
std::vector<std::string> graph_reports;
bool print_warnings = false;

int grass_blades = 0; // From the profile of each 60th frame.

void on_log(LPCSTR line)
{
    if (line && std::string_view(line).starts_with("* R5 texture"))
        texture_reports.push_back(line);
    if (const char* blades = line ? std::strstr(line, "detail_draws=") : nullptr)
        grass_blades = std::atoi(blades + std::strlen("detail_draws="));
    if (line && std::string_view(line).starts_with("* R5 graph shader stages"))
        graph_reports.push_back(line);
    if (!line || line[0] != '!')
        return;
    warnings.push_back(line);
    if (print_warnings)
        std::printf("%s\n", line);
}

void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    for (const std::string& line : warnings)
        std::fprintf(stderr, "    %s\n", line.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

bool has_vulkan_device()
{
    const VkInstanceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance = VK_NULL_HANDLE;
    if (volkInitialize() != VK_SUCCESS ||
        vkCreateInstance(&info, nullptr, &instance) != VK_SUCCESS)
    {
        return false;
    }
    volkLoadInstance(instance);
    u32 count = 0;
    const VkResult result = vkEnumeratePhysicalDevices(instance, &count, nullptr);
    vkDestroyInstance(instance, nullptr);
    return result == VK_SUCCESS && count != 0;
}

#if defined(_WIN32)
bool has_headless_surface()
{
    u32 count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions.data());
    return std::ranges::any_of(extensions, [](const VkExtensionProperties& extension)
        { return std::string_view(extension.extensionName) == VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME; });
}
#endif

struct Renderer
{
    Renderer()
    {
        xray::platform::WindowCreateDesc window;
        window.title = "R5 level loading";
        window.width = 64;
        window.height = 64;
        window.graphics = xray::platform::WindowGraphicsCapability::Vulkan;
        require(platform->create_main_window(window), "no window");
        u32 width = 0;
        u32 height = 0;
        float half_width = 0.f;
        float half_height = 0.f;
        // The game can end while a thread compiles its shaders.
        device.Create(nullptr, width, height, half_width, half_height, false);
        device.DestroyHW();
        graph_reports.clear();
        device.Create(nullptr, width, height, half_width, half_height, false);
        ::Render = &render;
        render.create();
    }

    // The number of visuals that did not become a part of the level.
    std::size_t load(const std::string& name)
    {
        warnings.clear();
        FS.get_path("$level$")->_set((name + "\\").c_str());
        IReader* level = FS.r_open("$level$", "level");
        require(level, name + " does not exist");
        render.level_Load(level);
        FS.r_close(level);
        require(render.getVisual(0) && render.getSector(0), name + " was dropped");
        return std::ranges::count_if(warnings, [](const std::string& line)
            { return line.find("skips the visual '$level$") != std::string::npos; });
    }

    std::unique_ptr<xray::platform::PlatformRuntime> platform =
        xray::platform::create_sdl_platform_runtime();
    R5RenderDeviceRender device{*platform};
    R5RenderInterface render{device};
};

enum VertexBuffer : u32
{
    Walls,
    Unsupported,
    Trees,
    TwoSided
};

void save_geometry(const std::string& path)
{
    const auto element = [](CMemoryWriter& writer, u16 stream, u16 offset, u8 type, u8 usage,
                             u8 index) {
        const D3DVERTEXELEMENT9 value = {stream, offset, type, D3DDECLMETHOD_DEFAULT, usage, index};
        writer.w(&value, sizeof(value));
    };
    CMemoryWriter geometry;
    const auto end = [&] { element(geometry, 0xff, 0, D3DDECLTYPE_UNUSED, 0, 0); };
    const auto lit_declaration = [&] {
        element(geometry, 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0);
        element(geometry, 0, 12, D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_NORMAL, 0);
        element(geometry, 0, 16, D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_TANGENT, 0);
        element(geometry, 0, 20, D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_BINORMAL, 0);
    };
    // The second three vertices have another light.
    const auto vertices = [&](u32 count, u32 words_after_position, u32 light = 0) {
        geometry.w_u32(count);
        for (u32 vertex = 0; vertex != count; ++vertex)
        {
            // The last vertices of the leaves have places of their own.
            geometry.w_float((vertex % 3 == 1 ? 1.f : 0.f) + (vertex >= 9 ? .5f : 0.f));
            geometry.w_float(vertex % 3 == 2 ? 1.f : 0.f);
            // The last wall vertex, which nothing uses.
            geometry.w_float(vertex == 7 ? std::numeric_limits<float>::quiet_NaN() : 0.f);
            for (u32 word = 0; word != words_after_position; ++word)
                geometry.w_u32(0x808080 | (word == 0 && vertex >= 3 ? light : 0) << 24);
        }
    };
    chunk(geometry, fsL_VB, [&] {
        geometry.w_u32(4);
        lit_declaration();
        element(geometry, 0, 24, D3DDECLTYPE_SHORT2, D3DDECLUSAGE_TEXCOORD, 0);
        element(geometry, 0, 28, D3DDECLTYPE_SHORT2, D3DDECLUSAGE_TEXCOORD, 1);
        end();
        vertices(8, 5);
        // No texture coordinates.
        element(geometry, 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0);
        end();
        vertices(3, 0);
        lit_declaration();
        element(geometry, 0, 24, D3DDECLTYPE_SHORT4, D3DDECLUSAGE_TEXCOORD, 0);
        end();
        vertices(3, 5);
        lit_declaration();
        element(geometry, 0, 24, D3DDECLTYPE_SHORT4, D3DDECLUSAGE_TEXCOORD, 0);
        end();
        vertices(12, 5, 200);
    });
    chunk(geometry, fsL_IB, [&] {
        // The trees have only three vertices and use only the first triangle. Behind these
        // two, there are three leaves: with both sides, with one side twice, with both sides.
        const u16 indices[] = {0, 1, 2, 4, 5, 6, 0, 1, 2, 2, 1, 0, 0, 1, 2, 0, 1, 2, 0, 1, 2, 2, 1, 0,
            // Of trees: a leaf with two lights, one whose back has two of them, and two detail
            // levels that share a triangle.
            0, 1, 2, 5, 4, 3, 0, 1, 2, 5, 4, 3, 0, 1, 2, 2, 1, 0, 0, 1, 2, 5, 4, 3, 0, 1, 2};
        geometry.w_u32(1);
        geometry.w_u32(static_cast<u32>(std::size(indices)));
        geometry.w(indices, sizeof(indices));
    });
    chunk(geometry, fsL_SWIS, [&] {
        geometry.w_u32(2);
        const auto windows = [&](std::initializer_list<u32> offsets, u16 triangles, u16 vertex_count) {
            for (int reserved = 0; reserved != 4; ++reserved)
                geometry.w_u32(0);
            geometry.w_u32(static_cast<u32>(offsets.size()));
            for (const u32 offset : offsets)
            {
                FSlideWindow window = {};
                window.offset = offset;
                window.num_tris = triangles;
                window.num_verts = vertex_count;
                geometry.w(&window, sizeof(window));
            }
        };
        windows({0}, 1, 3);
        windows({0, 3}, 2, 6);
    });
    save(path, geometry);
}

enum Shader : u16
{
    None,
    Wall,
    Tree,
    Glass,
    TreeWithoutTexture,
    Leaves,
    EmptyLeaves
};

constexpr const char* LeftOut = "left out";

struct Visual
{
    u8 type;
    u16 shader;
    u32 vertex_buffer = Walls;
    u32 vertex_count = 0;
    u32 first_index = 0;
    std::vector<u32> children = {};
    // Empty for a visual that must be loaded, and LeftOut for one that R4 misplaces.
    const char* defect = "";
    float radius = 1.f;
    u8 version = xrOGF_FormatVersion;
    u32 index_count = 3;
    u32 slide_windows = 0;
    u32 first_vertex = 0;
};

const std::vector<Visual>& visuals()
{
    static const std::vector<Visual> list = {
        // Contains itself and a visual that does not exist.
        {MT_HIERRARHY, None, Walls, 0, 0, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 15, 16, 21, 23, 24, 25, 26, 27, 99}},
        {MT_NORMAL, Wall, Walls, 3, 0},
        {MT_NORMAL, Wall, Walls, 7, 3},
        {MT_TREE_ST, Tree, Trees, 3, 0},
        {MT_TREE_PM, Tree, Trees, 3, 0},
        // As in the stock levels l05_bar and l10_radar.
        {MT_LOD, Wall, Walls, 0, 0, {3}, "", 0.f},
        {MT_TREE_ST, Glass, Trees, 3, 0, {}, LeftOut},
        {MT_TREE_ST, TreeWithoutTexture, Trees, 3, 0, {}, "the texture of the tree is missing"},
        {MT_TREE_ST, Tree, Trees, 3, 3, {}, "its triangles are invalid"},
        {MT_NORMAL, Wall, Unsupported, 3, 0, {}, "its geometry is outside the buffer"},
        {MT_NORMAL, Wall, 77, 3, 0, {}, "its buffer does not exist"},
        {200, Wall, Walls, 3, 0, {}, "unknown type"},
        {MT_NORMAL, Wall, Walls, 3, 0, {}, "unknown version", 1.f, 1},
        {MT_NORMAL, Wall, Walls, 3, 0},
        {MT_TREE_ST, Glass, Trees, 3, 0, {}, LeftOut},
        {MT_TREE_ST, Leaves, Trees, 3, 0},
        {MT_TREE_ST, EmptyLeaves, Trees, 3, 0},
        // Leaves with both sides, with one side twice, and with both sides, of which the
        // last visual uses one.
        {MT_NORMAL, Leaves, Walls, 3, 6, {}, "", 1.f, xrOGF_FormatVersion, 6},
        {MT_NORMAL, Leaves, Walls, 3, 12, {}, "", 1.f, xrOGF_FormatVersion, 6},
        {MT_NORMAL, Leaves, Walls, 3, 18, {}, "", 1.f, xrOGF_FormatVersion, 6},
        {MT_NORMAL, Wall, Walls, 3, 18},
        // Far away, a picture replaces its wall.
        {MT_LOD, Wall, Walls, 0, 0, {22}},
        {MT_NORMAL, Wall, Walls, 3, 0},
        {MT_TREE_ST, Leaves, TwoSided, 6, 24, {}, "", 1.f, xrOGF_FormatVersion, 6},
        {MT_TREE_ST, Leaves, TwoSided, 6, 30, {}, "", 1.f, xrOGF_FormatVersion, 12},
        {MT_TREE_PM, Leaves, TwoSided, 6, 42, {}, "", 1.f, xrOGF_FormatVersion, 9, 1},
        // The same triangles as the tree above: in something that does not sway, and with
        // vertices that make no pairs.
        {MT_NORMAL, Leaves, TwoSided, 6, 42, {}, "", 1.f, xrOGF_FormatVersion, 6},
        {MT_TREE_PM, Leaves, TwoSided, 6, 42, {}, "", 1.f, xrOGF_FormatVersion, 9, 1, 6},
    };
    return list;
}

void write_visual(CMemoryWriter& level, const Visual& visual)
{
    ogf_header header = {};
    header.format_version = visual.version;
    header.type = visual.type;
    header.shader_id = visual.shader;
    header.bb.max.set(visual.radius, visual.radius, visual.radius);
    header.bs.r = visual.radius;
    chunk(level, OGF_HEADER, [&] { level.w(&header, sizeof(header)); });
    if (!visual.children.empty())
    {
        chunk(level, OGF_CHILDREN_L, [&] {
            level.w_u32(static_cast<u32>(visual.children.size()));
            for (u32 child : visual.children)
                level.w_u32(child);
        });
    }
    if (visual.vertex_count != 0)
    {
        chunk(level, OGF_GCONTAINER, [&] {
            for (u32 value : {visual.vertex_buffer, visual.first_vertex, visual.vertex_count, 0u,
                     visual.first_index, visual.index_count})
                level.w_u32(value);
        });
    }
    if (visual.type == MT_TREE_ST || visual.type == MT_TREE_PM)
    {
        chunk(level, OGF_TREEDEF2, [&] {
            Fmatrix transform;
            transform.identity();
            level.w(&transform, sizeof(transform));
            for (int light = 0; light != 10; ++light)
                level.w_float(.5f);
        });
        chunk(level, OGF_SWICONTAINER, [&] { level.w_u32(visual.slide_windows); });
    }
    if (visual.type == MT_LOD)
    {
        chunk(level, OGF_LODDEF2, [&] {
            const R5LodVertex no_area[8 * 4] = {};
            level.w(no_area, sizeof(no_area));
        });
    }
}

void save_level(const std::string& path)
{
    CMemoryWriter level;
    chunk(level, fsL_SHADERS, [&] {
        level.w_u32(7);
        for (LPCSTR name : {"", "default/wall", "trees\\test/tree", "models\\window/wall",
                 "trees\\test/missing", "leaves\\test/tree", "leaves\\test/empty"})
            level.w_stringZ(name);
    });
    chunk(level, fsL_VISUALS, [&] {
        for (u32 index = 0; index != visuals().size(); ++index)
            chunk(level, index, [&] { write_visual(level, visuals()[index]); });
    });
    chunk(level, fsL_PORTALS, [&] {
        // No area, and a sector that does not exist.
        level.w_u16(0);
        level.w_u16(55);
        svector<Fvector, 6> corners;
        for (int corner = 0; corner != 3; ++corner)
            corners.push_back(Fvector().set(0.f, 0.f, 0.f));
        level.w(&corners, sizeof(corners));
    });
    chunk(level, fsL_SECTORS, [&] {
        u32 index = 0;
        for (u32 root : {0u, 999u})
        {
            chunk(level, index++, [&] {
                chunk(level, fsP_Root, [&] { level.w_u32(root); });
                chunk(level, fsP_Portals, [&] {
                    level.w_u16(0);
                    level.w_u16(99);
                });
            });
        }
    });
    save(path, level);
}

// An animated model is the only visual of this level.
void write_animated_model(CMemoryWriter& level)
{
    r5_test_model::write_model(level);
    chunk(level, OGF_CHILDREN, [&] {
        std::vector<vertBoned1W> vertices(3);
        for (std::size_t index = 0; index != vertices.size(); ++index)
        {
            vertBoned1W& vertex = vertices[index];
            vertex = {};
            vertex.P.set(index == 1 ? 1.f : 0.f, index == 2 ? 1.f : 0.f, 0.f);
            vertex.N.set(0.f, 0.f, -1.f);
            vertex.matrix = index % 2;
        }
        r5_test_model::write_surface(level, 0, 1, vertices, {0, 1, 2, 0, 2, 1});
    });
}

void save_model_level(const std::string& path)
{
    CMemoryWriter level;
    chunk(level, fsL_SHADERS, [&] {
        level.w_u32(1);
        level.w_stringZ("");
    });
    chunk(level, fsL_VISUALS, [&] {
        chunk(level, 0, [&] {
            write_animated_model(level);
        });
    });
    chunk(level, fsL_SECTORS, [&] {
        chunk(level, 0, [&] { chunk(level, fsP_Root, [&] { level.w_u32(0); }); });
    });
    save(path, level);
}

// One model of grass has a texture, and the other one has not.
// A meadow has it around the camera.
void save_details(const std::string& path, bool meadow = false)
{
    const u32 size = meadow ? 64 : 1;
    CMemoryWriter details;
    chunk(details, 0, [&] {
        for (u32 value : {meadow ? 4u : 3u, 2u, size / 2, size / 2, size, size}) // version, models, offset, size
            details.w_u32(value);
    });
    chunk(details, 1, [&] {
        u32 index = 0;
        for (LPCSTR texture : {"missing", "wall"})
        {
            chunk(details, index++, [&] {
                details.w_stringZ("details\\blend");
                details.w_stringZ(texture);
                details.w_u32(0);
                details.w_float(1.f);
                details.w_float(1.f);
                details.w_u32(3);
                details.w_u32(3);
                for (int vertex = 0; vertex != 3; ++vertex)
                {
                    details.w_float(vertex == 1 ? 1.f : 0.f);
                    details.w_float(vertex == 2 ? 1.f : 0.f);
                    for (int value = 0; value != 3; ++value)
                        details.w_float(0.f);
                }
                for (u16 corner : {0, 1, 2})
                    details.w_u16(corner);
            });
        }
    });
    chunk(details, 2, [&] {
        const u32 slot[4] = {0xffffffff, 0xffffffff};
        if (!meadow)
            details.w(slot, sizeof(slot));
        DetailSlot full;
        std::memset(&full, 0xff, sizeof(full)); // Four empty models and full density.
        full.w_id(0, 1);
        full.w_y(-1.5f, 1.f);
        for (u32 index = 0; meadow && index != size * size; ++index)
            details.w(&full, sizeof(full));
    });
    save(path, details);
}

constexpr int SmallLevels = 5;

// One wall for each texture. All levels share the first one.
std::vector<std::string> small_level_textures(int level)
{
    const std::string own = "own_" + std::to_string(level);
    return {"shared", own + "_a", own + "_b"};
}

void save_small_levels(const std::string& data)
{
    save_texture(data + "textures/effect.dds");
    save_texture(data + "textures/empty.dds", 0x00ffffff);
    for (int index = 0; index != SmallLevels; ++index)
    {
        const std::vector<std::string> textures = small_level_textures(index);
        CMemoryWriter level;
        chunk(level, fsL_SHADERS, [&] {
            level.w_u32(static_cast<u32>(textures.size() + 1));
            level.w_stringZ("");
            for (const std::string& texture : textures)
                level.w_stringZ(("default/" + texture).c_str());
        });
        chunk(level, fsL_VISUALS, [&] {
            Visual root = {MT_HIERRARHY, None, Walls, 0, 0, {}};
            for (u32 child = 1; child <= textures.size(); ++child)
                root.children.push_back(child);
            chunk(level, 0, [&] { write_visual(level, root); });
            for (u32 wall = 1; wall <= textures.size(); ++wall)
                chunk(level, wall, [&] {
                    write_visual(level, {MT_NORMAL, static_cast<u16>(wall), Walls, 3, 0}); });
        });
        chunk(level, fsL_SECTORS, [&] {
            chunk(level, 0, [&] { chunk(level, fsP_Root, [&] { level.w_u32(0); }); });
        });
        const std::string path = data + "levels/small_" + std::to_string(index) + "/";
        save(path + "level", level);
        save_geometry(path + "level.geom");
        for (const std::string& texture : textures)
            save_texture(data + "textures/" + texture + ".dds");
    }
}

// A wall at z = -2, before the visuals of a level.
void save_occluder(const std::string& path)
{
    CMemoryWriter occluders;
    chunk(occluders, 1, [&] {
        for (const auto& corners : {std::array{-1.f, -1.f, -1.f, 1.f, 1.f, 1.f},
                 std::array{-1.f, -1.f, 1.f, 1.f, 1.f, -1.f}})
        {
            for (std::size_t corner = 0; corner != 3; ++corner)
                occluders.w_fvector3(Fvector().set(corners[2 * corner] * 9.f, corners[2 * corner + 1] * 9.f, -2.f));
            occluders.w_u32(1);
        }
    });
    save(path, occluders);
}

// One pixel of 24 bits, and what a picture editor left behind it. The pages of the
// encyclopedia have such pixels, and many particle textures such an end.
void save_old_texture(const std::string& path)
{
    CMemoryWriter dds;
    dds.w("DDS ", 4);
    const u32 header[31] = {124, 0x100f, 1, 1, 4, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        32, 0x40, 0, 24, 0x00ff0000, 0x0000ff00, 0x000000ff, 0, 0x1000};
    dds.w(header, sizeof(header));
    dds.w("\x10\x20\x30" "CExtCEnd", 11);
    save(path, dds);
}

void save_game(const std::string& root)
{
    save_basic_game(root);
    const std::string data = root + "gamedata/";
    save(data + "configs/environment/environment.ltx", "[environment]\naltitude = 1\ndelta_longitude = 1\n"
        "min_dist_factor = 1\ntilt = 1\nsecond_propability = 1\nsky_color = 1\nsun_color = 1\nfog_color = 1\n");
    // The renderer compiles these two shaders of the game for the UI, which this
    // test does not draw.
    save(data + "shaders/r3/stub_notransform_t.vs", "float4 main() : SV_Position { return 0; }\n");
    save(data + "shaders/r3/stub_default.ps", "float4 main() : SV_Target { return 0; }\n");
    save_small_levels(data);
    save_old_texture(data + "textures/ui/page.dds");
    std::filesystem::copy(data + "levels/small_0", data + "levels/hidden");
    save_occluder(data + "levels/hidden/level.hom");
    std::filesystem::copy(data + "levels/small_0", data + "levels/meadow");
    save_details(data + "levels/meadow/level.details", true);
    std::filesystem::copy(data + "levels/meadow", data + "levels/hidden_meadow");
    save_occluder(data + "levels/hidden_meadow/level.hom");
    CMemoryWriter materials;
    chunk(materials, GAMEMTLS_CHUNK_VERSION, [&] { materials.w_u16(GAMEMTL_CURRENT_VERSION); });
    chunk(materials, GAMEMTLS_CHUNK_AUTOINC, [&] { materials.w_u32(1); materials.w_u32(0); });
    chunk(materials, GAMEMTLS_CHUNK_MTLS, [&] { chunk(materials, 0, [&] {
        chunk(materials, GAMEMTL_CHUNK_MAIN, [&] { materials.w_u32(0); materials.w_stringZ("earth"); });
        chunk(materials, GAMEMTL_CHUNK_FLAGS, [&] { materials.w_u32(0); });
        for (const auto& [id, values] : {std::pair{GAMEMTL_CHUNK_PHYSICS, 5}, {GAMEMTL_CHUNK_FACTORS, 4}})
            chunk(materials, id, [&] { for (int value = 0; value != values; ++value) materials.w_float(1.f); });
    }); });
    save(data + GAMEMTL_FILENAME, materials);
    const std::string level = data + "levels/damaged/";
    save_level(level + "level");
    save_geometry(level + "level.geom");
    save_details(level + "level.details");
    save_model_level(data + "levels/model/level");
    save_geometry(data + "levels/model/level.geom");
    CMemoryWriter model;
    write_animated_model(model);
    save(data + "meshes/actors/test_model.ogf", model);
}

void a_level_releases_the_textures_of_the_last_one(Renderer& renderer)
{
    const auto reports = [](const std::string& text) {
        return std::ranges::count_if(texture_reports, [&](const std::string& line)
            { return line.find(text) != std::string::npos; });
    };
    // Without a delay, the first scan after a level load releases.
    renderer.render.set_texture_retention(std::chrono::milliseconds(0));
    for (int index = 0; index != SmallLevels; ++index)
    {
        texture_reports.clear();
        const std::string name = "small_" + std::to_string(index);
        require(renderer.load(name) == 0, name + " lost a visual");
        require(reports("latest='shared'") == (index == 0 ? 1 : 0),
            name + " did not load the shared texture exactly once");
        require(reports("released") == 0, name + " released textures while it loaded");
        require(!renderer.render.ready_to_show(), name + " is shown without its textures");
        for (int scan = 0; scan != 3; ++scan)
            require(renderer.render.drain_released_resources(), "resources were not collected");
        // The level before this one had two textures of its own, and the first
        // level also had the one of an effect.
        const std::size_t kept = small_level_textures(index).size();
        const char* released = index == 1 ? "released: 3," : "released: 2,";
        require(reports("released: ") == 1 && reports(", kept " + std::to_string(kept) + ",") == 1 &&
                (index == 0 || reports(released) == 1),
            name + " did not release exactly the textures that it does not use: " +
                (texture_reports.empty() ? "" : texture_reports.back()));
        // An effect that comes and goes keeps its texture as long as the level.
        for (int flash = 0; index == 0 && flash != 4; ++flash)
        {
            IRenderVisual* wall = renderer.render.getVisual(1);
            wall->SetShaderTexture("default", "effect");
            require(renderer.render.drain_released_resources(), "resources were not collected");
            wall->ResetShaderTexture();
            for (int scan = 0; scan != 3; ++scan)
                require(renderer.render.drain_released_resources(), "resources were not collected");
            require(reports("latest='effect'") == 1 && reports("released: ") == 1,
                "the texture of an effect was released and loaded again");
        }
        renderer.render.level_Unload();
        require(renderer.render.drain_released_resources(), "resources were not collected");
        require(reports("released: ") == 1, name + " released textures with its unload");
    }
    renderer.render.set_texture_retention(std::chrono::seconds(30));
}

void a_level_is_ready_when_all_is_there(Renderer& renderer)
{
    // How many frames the level needs, or 1000 if it never gets ready.
    const auto wait = [&] {
        int frames = 0;
        for (; frames != 1000 && !renderer.render.ready_to_show(); ++frames)
        {
            require(renderer.render.drain_released_resources(), "resources were not collected");
            renderer.device.Begin();
            renderer.device.End();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return frames;
    };
    require(renderer.load("small_0") == 0, "the level was refused");
    int frames = wait();
    require(frames != 0 && frames != 1000, "the textures are ready after " + std::to_string(frames) + " frames");
    renderer.render.level_Unload();

    // Its textures that do not exist hold nothing up. Neither does grass that is off.
    const Flags32 flags = psDeviceFlags;
    psDeviceFlags.set(rsDetails, FALSE);
    renderer.load("damaged");
    frames = wait();
    require(frames != 1000, "a level without grass never gets ready");
    psDeviceFlags.set(rsDetails, TRUE);
    require(!renderer.render.ready_to_show(), "the level is ready without its grass");
    psDeviceFlags = flags;
    renderer.render.level_Unload();
}

// CParticlesObject and all its users expect an effect for each name.
void unknown_particles_do_not_end_the_game(Renderer& renderer)
{
    warnings.clear();
    for (LPCSTR name : {"a\\typo", "a\\typo", "", static_cast<LPCSTR>(nullptr)})
    {
        IRenderVisual* visual = renderer.render.model_CreateParticles(name);
        IParticleCustom* particles = smart_cast<IParticleCustom*>(visual);
        require(particles && particles->GetTimeLimit() > 0.f, "no effect for an unknown name");
        particles->Play();
        particles->OnFrame(20);
        require(particles->ParticlesCount() == 0, "an unknown effect has particles");
        renderer.render.model_Delete(visual, TRUE);
    }
    require(warnings.size() == 2 && warnings[0].find("'a\\typo'") != std::string::npos,
        "each unknown name must be reported once");
}

void the_interface_shows_old_textures()
{
    warnings.clear();
    IUIShader* shader = RenderFactory->CreateUIShader();
    shader->create("hud\\default", "ui\\page");
    require(shader->inited() && warnings.empty(), "a picture of the interface was refused");
    RenderFactory->DestroyUIShader(shader);
}

// The renderer makes the mesh of a model in the first frame that shows it, and frees
// it with the level. Render() needs the objects of the game, so nothing is drawn.
// An object of the game in a sector of the level.
struct TestObject final : CObject
{
    explicit TestObject(IRender_Sector* sector)
    {
        cNameSect_set("test_stalker");
        cNameVisual_set("actors\\test_model");
        renderable.xform.identity();
        // Without the light of the level, whose collision geometry does not exist.
        renderable.pROS_Allowed = FALSE;
        spatial.type |= STYPE_RENDERABLE;
        spatial.sphere.set({0.f, 0.f, 0.f}, 1.f);
        spatial_register();
        spatial.sector = sector;
        spatial.type &= ~STYPEFLAG_INVALIDSECTOR;
    }
    ~TestObject() override
    {
        spatial_unregister();
    }
    void renderable_Render() override
    {
        ::Render->set_Transform(&renderable.xform);
        ::Render->add_Visual(renderable.visual);
    }
};

void animated_models_get_their_mesh_when_they_are_seen(Renderer& renderer)
{
    require(renderer.load("model") == 0, "the model was refused");
    const auto* skeleton = dynamic_cast<R5SkeletalVisual*>(renderer.render.getVisual(0));
    require(skeleton && skeleton->source_geometry().size() == 1, "the model has no surface");
    const auto& surface = skeleton->source_geometry().front();
    const auto frame = [&] {
        Fmatrix view;
        Fmatrix projection;
        view.build_camera_dir({0.f, 0.f, -3.f}, {0.f, 0.f, 1.f}, {0.f, 1.f, 0.f});
        projection.build_projection(deg2rad(60.f), 1.f, .1f, 100.f);
        Device.vCameraPosition.set(0.f, 0.f, -3.f);
        Device.mProjectHud = projection;
        Device.mFullTransform.mul(projection, view);
        renderer.device.Begin();
        renderer.device.SetCacheXform(view, projection);
        renderer.render.Calculate();
        renderer.device.End();
    };
    require(!surface.mesh, "a model that nobody has seen uses video memory");
    frame();
    require(surface.mesh && xray::render::r5::valid_handle_value(surface.mesh->handle()),
        "a visible model has no mesh");
    const auto mesh = surface.mesh.get();
    frame();
    require(surface.mesh.get() == mesh, "the mesh was made again");
    {
        const TestObject object(renderer.render.getSector(0));
        renderer.render.capture_draws();
        frame();
        const auto draws = renderer.render.take_captured_draws();
        const auto drawn = std::ranges::find(draws, std::string_view("test_stalker"),
            &xray::render::r5::R5CapturedDraws::object);
        require(drawn != draws.end(), "a capture does not name the object that is drawn");
        require(drawn->model == "actors\\test_model" && drawn->shader == surface.shader.c_str() &&
                drawn->texture == surface.texture.c_str() && drawn->camera && !drawn->hud,
            "a capture describes an animated model wrongly: " + drawn->model + ", " + drawn->shader +
                ", " + drawn->texture);
        require(drawn->count == 1 && drawn->triangles != 0 &&
                drawn->triangles == surface.indices32.size() / 3,
            "a capture counts the triangles of an animated model wrongly");
        const auto level = std::ranges::find(draws, std::string_view("level"), &xray::render::r5::R5CapturedDraws::object);
        require(level != draws.end() && level->triangles == drawn->triangles,
            "a capture does not separate an object from the level");
        frame();
        require(renderer.render.take_captured_draws().empty(), "draws are described without a capture");
    }
    require(std::ranges::none_of(warnings, [](const std::string& line) {
            return line.find("skeletal") != std::string::npos ||
                line.find("not admitted") != std::string::npos; }),
        "the model was omitted");
    renderer.render.level_Unload();
    for (int count = 0; count != 4; ++count)
        frame();
}

// What the camera draws from there.
// Without "unseen", only what the camera sees.
std::vector<xray::render::r5::R5CapturedDraws> look_from(
    Renderer& renderer, float z, bool unseen = false, IGame_Persistent* persistent = nullptr,
    std::vector<xray::render::r5::R5CapturedShadowMap>* maps = nullptr)
{
    TestObject object(renderer.render.getSector(0));
    // The bounds of the test model reach around the occluder.
    object.spatial.sphere.set({0.f, 0.f, 0.f}, 1.f);
    Fmatrix view;
    Fmatrix projection;
    view.build_camera_dir({.5f, .5f, z}, {0.f, 0.f, 1.f}, {0.f, 1.f, 0.f});
    projection.build_projection(deg2rad(60.f), 1.f, .1f, 100.f);
    Device.vCameraPosition.set(.5f, .5f, z);
    Device.mProjectHud = projection;
    Device.mFullTransform.mul(projection, view);
    renderer.device.Begin();
    renderer.render.set_view_projection(view, projection);
    renderer.render.capture_draws();
    renderer.render.Calculate();
    // The shadow maps are known when the frame is drawn.
    std::vector<xray::render::r5::R5CapturedDraws> draws;
    if (!maps)
        draws = renderer.render.take_captured_draws();
    if (persistent)
    {
        // Draws the frame. Only this part of the renderer asks for the settings of the game.
        g_pGamePersistent = persistent;
        renderer.render.Render();
        g_pGamePersistent = nullptr;
    }
    if (maps)
        draws = renderer.render.take_captured_draws(maps);
    std::erase_if(draws, [unseen](const auto& draw) { return !unseen && !draw.camera; });
    renderer.device.End();
    return draws;
}

void an_empty_cutout_is_not_drawn(Renderer& renderer)
{
    renderer.load("damaged");
    // How often a shader draws a texture, once that is loaded.
    const auto count = [&](const std::string& shader, const std::string& texture) {
        for (int frame = 0; frame != 1000 && !renderer.render.ready_to_show(); ++frame)
        {
            require(renderer.render.drain_released_resources(), "resources were not collected");
            look_from(renderer, -8.f);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        std::uint32_t draws = 0;
        for (const auto& draw : look_from(renderer, -8.f))
            draws += draw.shader == shader && draw.texture == texture ? draw.count : 0;
        return draws;
    };
    require(count("leaves\\test", "tree") == 6 && count("leaves\\test", "empty") == 0,
        "a tree without a visible leaf is drawn");
    IRenderVisual* wall = renderer.render.getVisual(1);
    wall->SetShaderTexture("leaves\\test", "empty");
    require(count("leaves\\test", "empty") == 0, "a wall without a visible pixel is drawn");
    wall->SetShaderTexture("default", "empty");
    require(count("default", "empty") == 1, "a wall without an alpha test vanished");
    wall->ResetShaderTexture();
    renderer.render.level_Unload();
}

// An explicit instantiation may name a private member.
template <auto Member>
struct RevealBlocks
{
    friend std::size_t memory_blocks(const CDetailManager::PSS& pool) { return (pool.*Member).size(); }
};
std::size_t memory_blocks(const CDetailManager::PSS& pool);
template struct RevealBlocks<&CDetailManager::PSS::blocks>;

// A slot that moves to another place gives its blades back. AddressSanitizer looks here
// for blades that are drawn after that.
void only_blades_of_the_slot_are_drawn()
{
    CDetailManager details;
    details.Load();
    const auto look_from = [&](float z, float direction) {
        const Fvector eye = {0.f, 0.f, z};
        Fmatrix view;
        Fmatrix projection;
        view.build_camera_dir(eye, {0.f, 0.f, direction}, {0.f, 1.f, 0.f});
        projection.build_projection(deg2rad(60.f), 1.f, .1f, 100.f);
        ++Device.dwFrame;
        Device.vCameraPosition_saved = eye;
        Device.mFullTransform.mul(projection, view);
        Device.mFullTransform_saved = Device.mFullTransform;
        require(details.r5_UpdateVisible(), "the meadow has no grass");
        // The pool gives a blade to another slot at once, so the slot counts.
        std::unordered_map<const CDetailManager::SlotItem*, const CDetailManager::SlotPart*> owners;
        for (u32 slot = 0; slot != dm_cache_size; ++slot)
            for (const auto& part : details.cache_pool[slot].G)
                for (const auto* blade : part.items)
                    owners.emplace(blade, &part);
        std::size_t drawn = 0;
        float scale = 0.f;
        for (const auto& variant : details.m_visibles)
            for (const auto& model : variant)
                for (const auto* bucket : model)
                    for (const auto* blade : *bucket)
                    {
                        const auto owner = owners.find(blade);
                        require(owner != owners.end() && bucket >= owner->second->r_items &&
                                bucket < owner->second->r_items + 3,
                            "a slot draws a blade that it does not have");
                        scale += blade->scale_calculated;
                        ++drawn;
                    }
        require(drawn == 0 || scale > 0.f, "the blades have no size");
        return drawn;
    };
    require(look_from(-50.f, 1.f) > 20, "no grass grows");
    // All slots move at once and are filled in the same frame.
    require(look_from(50.f, -1.f) > 20, "the grass of the new place is late");
    // Most slots move and wait for their blades. The camera looks at their old places.
    look_from(-40.f, 1.f);
    // A row of slots moves with each second step.
    for (float z = 50.f; z > -50.f; z -= 1.f)
        look_from(z, 1.f);
    // Now all ground is too steep.
    const float slope = std::exchange(ps_ssfx_terrain_grass_slope, -.1f);
    const std::size_t blocks = memory_blocks(details.poolSI);
    // Each jump fills all slots.
    for (int jump = 0; jump != 10; ++jump)
        look_from(jump % 2 == 0 ? 50.f : -50.f, 1.f);
    ps_ssfx_terrain_grass_slope = slope;
    require(memory_blocks(details.poolSI) <= blocks, "blades that do not grow take memory");
    details.Unload();
}

// Its own thread finds the grass. A thread sanitizer looks here for shared data.
void grass_grows_beside_the_level(Renderer& renderer)
{
    GMLib.Load();
    g_SpatialSpacePhysic = xr_new<ISpatial_DB>();
    auto* const level = static_cast<IGame_Level*>(xr_malloc(sizeof(IGame_Level))); // Zeroed.
    CObjectSpace& space = *new (&level->ObjectSpace) CObjectSpace;
    std::array<Fvector, 4> corners;
    for (std::size_t corner = 0; corner != corners.size(); ++corner)
        corners[corner].set(corner % 2 == 0 ? -70.f : 70.f, -1.f, corner < 2 ? -70.f : 70.f);
    std::array<CDB::TRI, 2> ground = {};
    constexpr u32 faces[2][3] = {{0, 2, 1}, {1, 2, 3}};
    for (std::size_t face = 0; face != ground.size(); ++face)
        std::copy_n(faces[face], 3, ground[face].verts);
    hdrCFORM header = {CFORM_CURRENT_VERSION, 4, 2, {}};
    header.aabb.set(-70.f, -70.f, -70.f, 70.f, 70.f, 70.f);
    space.Create(corners.data(), ground.data(), header, nullptr);
    g_pGameLevel = level;

    Fmatrix view;
    Fmatrix projection;
    const Fvector eye = {0.f, 0.f, -3.f};
    view.build_camera_dir(eye, {0.f, 0.f, 1.f}, {0.f, 1.f, 0.f});
    projection.build_projection(deg2rad(60.f), 1.f, .1f, 100.f);
    const auto count_in = [&](LPCSTR name) {
        require(renderer.load(name) == 0, "the meadow lost a visual");
        grass_blades = 0;
        for (int frame = 0; frame != 300; ++frame)
        {
            ++Device.dwFrame;
            Device.vCameraPosition = Device.vCameraPosition_saved = eye;
            Device.mProjectHud = projection;
            Device.mFullTransform.mul(projection, view);
            Device.mFullTransform_saved = Device.mFullTransform;
            renderer.device.Begin();
            // Not by way of the device, which does not know the renderer here.
            renderer.render.set_view_projection(view, projection);
            renderer.render.Calculate();
            renderer.device.End();
        }
        return grass_blades;
    };
    const int hidden = count_in("hidden_meadow");
    renderer.render.level_Unload();
    const int open = count_in("meadow");
    std::printf("grass: %d blades, %d behind an occluder\n", open, hidden);
    require(open > 20, "no grass grows");
    // A part of the grass stands before the occluder.
    require(hidden * 2 < open, "an occluder does not hide the grass behind it");
    only_blades_of_the_slot_are_drawn();
    renderer.render.level_Unload();
    g_pGameLevel = nullptr;
}

void occluders_hide_what_is_behind_them(Renderer& renderer)
{
    // The number of draws, of the level and of an object.
    const auto count_from = [&](float z) {
        std::array<std::uint32_t, 2> seen = {};
        for (const auto& draw : look_from(renderer, z))
        {
            if (draw.object == "level")
                seen[0] += draw.count;
            else if (draw.object == "test_stalker")
                seen[1] += draw.count;
        }
        return seen;
    };
    require(renderer.load("small_0") == 0, "the open level was refused");
    const auto open = count_from(-8.f);
    require(open[0] != 0 && open[1] == 1, "the camera sees nothing without an occluder");
    renderer.render.level_Unload();
    require(renderer.load("hidden") == 0, "the level with an occluder was refused");
    const auto hidden = count_from(-8.f);
    require(hidden == std::array<std::uint32_t, 2>{0, 0}, "the camera sees " + std::to_string(hidden[0]) +
        " draws of the level and " + std::to_string(hidden[1]) + " of an object behind an occluder");
    require(count_from(-1.5f) == open, "an occluder behind the camera hides something");
    renderer.render.level_Unload();
    require(renderer.load("small_0") == 0, "the open level was refused");
    require(count_from(-8.f) == open, "the occluder of the last level stayed");
    renderer.render.level_Unload();
}

struct TestPersistent final : IGame_Persistent
{
    void RegisterModel(IRenderVisual*) override {}
    float MtlTransparent(u32) override { return 1.f; }
    void Statistics(CGameFont*) override {}
};

// The map stays while the camera comes closer. So it must not matter that small walls have no
// shadow far away, nor that a picture replaces a distant thing.
void a_lamp_keeps_the_same_walls_from_everywhere(Renderer& renderer)
{
    renderer.load("damaged");
    IRender_Light* const lamp = renderer.render.light_create();
    lamp->set_type(IRender_Light::POINT);
    lamp->set_shadow(true);
    lamp->set_position({.5f, .5f, 6.f});
    lamp->set_range(20.f);
    lamp->set_color(1.f, 1.f, 1.f);
    lamp->set_active(true);
    // R4 fades lamps by their size on the screen, and this window is tiny.
    const float fade = ps_r2_slight_fade;
    ps_r2_slight_fade = 1e6f;
    auto* const persistent = xr_new<TestPersistent>(); // It stays: its end needs more of the game.
    // The draws in all maps of the lamp that belong to what they keep.
    const auto kept_from = [&](float z) {
        // For each side with a map, the draws with what it keeps, and those of what moves alone.
        std::map<std::string, std::array<std::uint32_t, 2>> draws;
        // The textures arrive during the first frames, and the level is drawn every 64 frames.
        for (int frame = 0; frame != 200; ++frame)
        {
            ++Device.dwFrame;
            std::vector<xray::render::r5::R5CapturedShadowMap> maps;
            look_from(renderer, z, true, persistent, &maps);
            for (const auto& map : maps)
            {
                if (!map.drawn.empty())
                    draws[map.view][map.with_level ? 0 : 1] = map.draws;
            }
        }
        // The walls lie between the camera and the lamp.
        const auto [whole, moving] = draws["south"];
        std::printf("lamp: seen from %.0f m, it draws %u things, of which %u move\n", -z, whole, moving);
        std::fflush(stdout);
        return whole - moving;
    };
    const std::uint32_t near = kept_from(-3.f);
    const std::uint32_t as_picture = kept_from(-20.f);
    const std::uint32_t far = kept_from(-60.f);
    // With this setting, the camera still sees the walls there, but without a shadow.
    const int optimization = std::exchange(opt_static, 1);
    const std::uint32_t seen = kept_from(-60.f);
    opt_static = optimization;
    ps_r2_slight_fade = fade;
    lamp->set_active(false);
    renderer.render.light_destroy(lamp);
    renderer.render.level_Unload();
    require(near != 0 && as_picture == near, "a lamp forgets the wall of a distant thing with a picture");
    require(far == near, "a lamp forgets small walls that are far from the camera");
    require(seen == near, "a lamp forgets small walls that the camera sees without a shadow");
}

// A lamp in view whose light reaches nothing that the picture shows costs nothing. The first
// frame in which it does has all of its maps.
void a_lamp_that_lights_nothing_has_no_maps(Renderer& renderer)
{
    renderer.load("damaged");
    IRender_Light* const lamp = renderer.render.light_create();
    lamp->set_type(IRender_Light::POINT);
    lamp->set_shadow(true);
    lamp->set_position({.5f, .5f, 40.f});
    lamp->set_range(5.f);
    lamp->set_color(1.f, 1.f, 1.f);
    lamp->set_active(true);
    // R4 fades lamps by their size on the screen, and this window is tiny.
    const float fade = std::exchange(ps_r2_slight_fade, 1e6f);
    auto* const persistent = xr_new<TestPersistent>(); // It stays: its end needs more of the game.
    const auto new_maps = [&] {
        ++Device.dwFrame;
        std::vector<xray::render::r5::R5CapturedShadowMap> maps;
        look_from(renderer, -20.f, true, persistent, &maps);
        require(std::ranges::all_of(maps, [](const auto& map) { return map.size != 0; }), "a map has no size");
        return std::ranges::count(maps, std::string("new"), &xray::render::r5::R5CapturedShadowMap::drawn);
    };
    const auto in_vain = new_maps() + new_maps() + new_maps();
    std::ptrdiff_t for_visitor = 0;
    {
        // It stands beside all sectors, as a character in a door can.
        TestObject visitor(renderer.render.getSector(0));
        visitor.spatial.sphere.set({.5f, .5f, 44.f}, 1.f);
        for_visitor = new_maps();
    }
    const auto after_visitor = new_maps();
    lamp->set_position({.5f, .5f, 4.f});
    const auto for_level = new_maps();
    ps_r2_slight_fade = fade;
    lamp->set_active(false);
    renderer.render.light_destroy(lamp);
    renderer.render.level_Unload();
    std::printf("lamp: %td new maps in vain, %td for a character, %td for the level\n",
        in_vain + after_visitor, for_visitor, for_level);
    std::fflush(stdout);
    require(in_vain == 0 && after_visitor == 0, "a lamp that lights nothing has maps");
    require(for_visitor > 0, "the lamp of a character beside the level has no maps");
    require(for_level > 0, "a lamp has no maps in the first frame that shows its light");
}

// The bounds in the level files are those without wind. The trees stand 4 m behind the camera.
void the_wind_moves_trees_into_the_view(Renderer& renderer)
{
    renderer.load("damaged");
    const float amplitude = ps_r__Tree_w_amp;
    const auto trees = [&](float wind) {
        ps_r__Tree_w_amp = wind;
        std::uint32_t count = 0;
        // The textures arrive during the first frames.
        for (int frame = 0; frame != 200 && count == 0; ++frame)
        {
            for (const auto& draw : look_from(renderer, 4.f))
                count += draw.object == "level" ? draw.count : 0;
        }
        return count;
    };
    const std::uint32_t in_storm = trees(.5f);
    const std::uint32_t in_calm = trees(.005f);
    ps_r__Tree_w_amp = amplitude;
    renderer.render.level_Unload();
    require(in_calm == 0, "the camera sees what is behind it");
    require(in_storm != 0, "a tree is missing that the wind moves into the view");
}

// The shadow map of a lamp keeps the walls, so that later frames do not collect them. The
// camera looks away from them.
void a_lamp_asks_for_the_walls_once(Renderer& renderer)
{
    renderer.load("damaged");
    IRender_Light* const lamp = renderer.render.light_create();
    lamp->set_type(IRender_Light::POINT);
    lamp->set_shadow(true);
    lamp->set_position({.5f, .5f, 6.f});
    lamp->set_range(20.f);
    lamp->set_color(1.f, 1.f, 1.f);
    auto* const persistent = xr_new<TestPersistent>(); // It stays: its end needs more of the game.
    // The draws of walls, of all else in the level, and of the character behind the camera.
    const auto look = [&] {
        std::array<std::uint32_t, 3> draws = {};
        ++Device.dwFrame;
        for (const auto& draw : look_from(renderer, 4.f, true, persistent))
        {
            if (draw.object == "level")
                draws[draw.texture == "wall" ? 0 : 1] += draw.count;
            else if (draw.object == "test_stalker")
                draws[2] += draw.count;
        }
        return draws;
    };
    look();
    require(look()[0] == 0, "the camera or the sun sees the walls");
    lamp->set_active(true);
    int with_walls = 0, with_trees = 0, with_character = 0;
    constexpr int Frames = 200;
    for (int frame = 0; frame != Frames; ++frame)
    {
        const auto draws = look();
        with_walls += draws[0] != 0;
        with_trees += draws[1] != 0;
        with_character += draws[2] != 0;
    }
    std::printf("lamp: walls in %d, trees in %d and a character in %d of %d frames\n",
        with_walls, with_trees, with_character, Frames);
    lamp->set_active(false);
    renderer.render.light_destroy(lamp);
    renderer.render.level_Unload();
    // At first, and then every 64 frames.
    require(with_walls >= 3 && with_walls <= 6, "the maps of a lamp ask for the walls too often or never again");
    require(with_trees >= Frames - 1, "a tree that sways is missing in the maps of a lamp");
    require(with_character >= Frames - 1, "a character is missing in the maps of a lamp");
}

void damaged_parts_do_not_cost_the_level(Renderer& renderer)
{
    const std::size_t skipped = renderer.load("damaged");
    std::size_t defects = 0;
    for (std::size_t index = 0; index != visuals().size(); ++index)
    {
        const Visual& expected = visuals()[index];
        const std::string name = "visual " + std::to_string(index);
        IRenderVisual* visual = renderer.render.getVisual(static_cast<int>(index));
        require(visual, name + " lost its number");
        const std::string prefix = "'$level$:" + std::to_string(index) + "' ";
        const auto complaint = std::ranges::find_if(warnings, [&](const std::string& line)
            { return line.find(prefix) != std::string::npos; });
        if (*expected.defect == 0)
        {
            require(visual->getType() == expected.type && complaint == warnings.end(),
                name + " was refused");
            continue;
        }
        if (expected.defect == LeftOut)
        {
            require(visual->getType() != expected.type, name + " was not left out");
            require(complaint == warnings.end(), name + " was reported as a defect");
            continue;
        }
        ++defects;
        require(complaint != warnings.end() &&
                complaint->find(expected.defect) != std::string::npos,
            name + " was not reported as: " + expected.defect);
    }
    require(skipped == defects, "the number of skipped visuals is wrong");
    require(renderer.render.getSector(1), "a sector without a visual lost its number");
    const auto reported = [](const char* text) {
        return std::ranges::any_of(warnings, [&](const std::string& line)
            { return line.find(text) != std::string::npos; });
    };
    require(reported("1 vertices without a valid position") && reported("visual 0 is a part of itself") &&
            reported("visual 0 names children that do not exist") &&
            reported("skips the model 0 with the texture 'missing'") &&
            !reported("skips the model 1") && !reported("the level has no grass"),
        "a damaged part was not reported");
    renderer.render.level_Unload();
}

void equal_visuals_share_their_geometry(Renderer& renderer)
{
    const auto visual = [&](int index) -> R5RenderVisual& {
        return static_cast<R5RenderVisual&>(*renderer.render.getVisual(index)); };
    std::size_t first_place = 0;
    for (int run = 0; run != 3; ++run)
    {
        renderer.load("damaged");
        // 1 and 13 are the same, 2 has other triangles.
        const xray::render::r5::GeometryRecord* shared = visual(1).geometry().get();
        require(shared && visual(2).geometry() && visual(2).geometry().get() != shared,
            "different triangles share a geometry");
        require(visual(13).geometry().get() == shared, "equal visuals have two geometries");
        if (run == 0)
            first_place = shared->registry_index();
        require(shared->registry_index() == first_place, "the place of a released geometry stays empty");

        // Only the shader differs, then only the texture.
        for (const auto& [shader, texture] : {std::pair("models\\window", "wall"), std::pair("default", "effect")})
        {
            visual(13).SetShaderTexture(shader, texture);
            const xray::render::r5::GeometryRecord* changed = visual(13).geometry().get();
            require(changed && changed != shared && changed->material() != shared->material() &&
                    changed->slice() == shared->slice(),
                std::string("the material ") + shader + " with " + texture + " is not apart");
            require(visual(1).geometry().get() == shared, "a visual changed the material of another one");
            visual(13).ResetShaderTexture();
            require(visual(13).geometry().get() == shared, "a visual does not share its geometry again");
        }
        renderer.render.level_Unload();
        require(renderer.render.drain_released_resources(), "resources were not collected");
    }
}

void leaves_with_two_sides_are_found(Renderer& renderer)
{
    renderer.load("damaged");
    const auto has_copies = [&](int index) {
        const auto& geometry = static_cast<R5RenderVisual&>(*renderer.render.getVisual(index)).geometry();
        require(geometry != nullptr, "visual " + std::to_string(index) + " has no geometry");
        return geometry->slice().has_copies;
    };
    require(has_copies(17), "a leaf with two sides was not found");
    require(!has_copies(18), "a leaf without a back side would lose its shadow");
    require(!has_copies(19) && !has_copies(20), "a visual shares a part of these triangles");
    require(!has_copies(1), "a wall has two sides");
    // It has the same triangles as a tree in the wind.
    const auto& still = static_cast<R5RenderVisual&>(*renderer.render.getVisual(26)).geometry();
    require(still && !still->slice().two_sided && still->slice().index_count == 6,
        "a leaf that does not sway lost one of its copies");
    renderer.render.level_Unload();
}

void leaves_in_the_wind_are_drawn_once(Renderer& renderer)
{
    renderer.load("damaged");
    for (int frame = 0; frame != 1000 && !renderer.render.ready_to_show(); ++frame)
    {
        require(renderer.render.drain_released_resources(), "resources were not collected");
        look_from(renderer, -8.f);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const auto leaves = [&](int one_copy) {
        std::pair<std::uint32_t, std::uint64_t> count = {};
        ps_r5_one_leaf_copy = one_copy;
        for (const auto& draw : look_from(renderer, -8.f))
        {
            if (draw.shader != "leaves\\test" || draw.texture != "tree")
                continue;
            count.first += draw.count;
            count.second += draw.triangles;
        }
        return count;
    };
    // One side without a back, one of a leaf, one of a detail level, all four of a leaf that
    // has three lights, and all two of what shares the triangles of the detail level.
    require(leaves(0) == std::pair(6u, std::uint64_t{1 + 2 + 2 + 4 + 2 + 2}), "a tree does not have the triangles of its file");
    const auto [trees, triangles] = leaves(1);
    require(trees == 6 && triangles == 1 + 1 + 1 + 4 + 2 + 2,
        std::to_string(trees) + " leaves have " + std::to_string(triangles) + " triangles instead of 11");
    renderer.render.level_Unload();
}

std::string read_text(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    require(file.good(), path.string() + " was not written");
    return {std::istreambuf_iterator<char>(file), {}};
}

// The first number in a report.
std::size_t compiled_shaders(const std::string& report)
{
    return std::strtoull(report.c_str() + report.find(':') + 1, nullptr, 10);
}

void the_shaders_of_the_game_are_ready_before_its_graph(Renderer& renderer)
{
    const auto draw = [&](bool gameplay) {
        warnings.clear();
        renderer.device.request_gameplay_graph(gameplay);
        renderer.device.Begin();
        renderer.device.End();
    };
    require(graph_reports.size() == 1, "the graph of the menu was not reported");
    const std::size_t menu = compiled_shaders(graph_reports[0]);
    draw(true);
    require(graph_reports.size() == 3 && graph_reports[1].find("before the switch") != std::string::npos,
        "the graph of the game was not published in the first frame");
    require(compiled_shaders(graph_reports[1]) > 50, "the thread did not compile: " + graph_reports[1]);
    require(compiled_shaders(graph_reports[2]) == menu, "the switch had to compile: " + graph_reports[2]);

    // Each graph is made once, until a setting changes that is a part of it.
    draw(false);
    draw(true);
    draw(false);
    require(graph_reports.size() == 3, "a graph was made again: " + graph_reports.back());
    ps_r__tf_Mipbias += .5f;
    draw(false);
    draw(true);
    require(graph_reports.size() == 4 && warnings.empty(), "the graph of the game has old settings");

    // After a reload, the switch sees a changed shader, and names the one that is wrong.
    draw(false);
    const std::string path = "gamedata/shaders/r5/post/smaa.hlsl";
    const std::string shader = read_text(path);
    save(path, shader + "\nthis is wrong\n");
    require(renderer.device.ReloadShaders(), "the shaders of the menu were not loaded again");
    draw(true);
    require(warnings.size() == 1 && warnings[0].find("graph switch rejected") != std::string::npos &&
            warnings[0].find("smaa.hlsl") != std::string::npos,
        "a wrong shader was not reported");
    save(path, shader);
    draw(true);
    require(warnings.empty(), "the repaired shader was refused");
    draw(false);
}

// Without a level only the final picture exists. xray.r5_vulkan_device checks the
// images of the game.
void a_capture_is_a_complete_folder(Renderer& renderer)
{
    const std::string game = std::filesystem::current_path().string();
    Msg("* opened %s/db for %s", game.c_str(), Core.UserName);
    const auto frame = [&renderer] {
        renderer.device.Begin();
        renderer.device.End();
    };
    frame();
    require(renderer.device.CaptureFrame(), "the capture was refused");
    require(!renderer.device.CaptureFrame(), "two captures at once");
    frame();
    const auto start = std::chrono::steady_clock::now();
    while (!renderer.device.CaptureFrame())
    {
        require(std::chrono::steady_clock::now() - start < std::chrono::seconds(20), "the capture does not end");
        frame();
    }
    std::vector<std::filesystem::path> folders;
    for (const auto& entry : std::filesystem::directory_iterator("appdata/captures"))
        folders.push_back(entry.path());
    require(folders.size() == 1 && folders[0].string().ends_with("_menu"), "not exactly one folder");
    require(read_text(folders[0] / "final.png").starts_with("\x89PNG"), "the picture is no PNG file");
    const std::string json = read_text(folders[0] / "capture.json");
    const std::string log = read_text(folders[0] / "log.txt");
    for (const char* member : {"\"commit\": \"", "\"gpu\": \"", "\"graph_nodes\": [", "\"slowest_frames\": [",
             "\"memory_mb\": {", "\"shadow_maps\": [", "\"draws\": [", "\"file\": \"final.png\""})
        require(json.find(member) != std::string::npos, std::string("the capture has no ") + member);
    require(log.find("* opened <game>/db for <user>") != std::string::npos, "the last log lines are missing");
    require((json + log).find(game) == std::string::npos, "the capture names the folder of the game");
}
// Rooms that follow each other along +z, with a wall every 10 m and openings in the walls.
struct Rooms
{
    using Opening = std::array<float, 4>; // left, right, bottom, top

    // The levels extend some hundred metres from their origin.
    explicit Rooms(const std::vector<std::vector<Opening>>& walls,
        const Fvector& origin = Fvector().set(0.f, 0.f, 0.f))
    {
        for (u32 room = 0; room <= walls.size(); ++room)
        {
            sectors.push_back(std::make_unique<xray::render::r5::R5LevelSector>());
            sectors.back()->id = room;
            sectors.back()->bounds.set(-30.f, -15.f, 10.f * static_cast<float>(room),
                30.f, 15.f, 10.f * static_cast<float>(room + 1));
            sectors.back()->bounds.min.add(origin);
            sectors.back()->bounds.max.add(origin);
        }
        for (u32 wall = 0; wall != walls.size(); ++wall)
        {
            const float z = 10.f * static_cast<float>(wall + 1);
            for (const auto& [left, right, bottom, top] : walls[wall])
            {
                const u16 index = static_cast<u16>(portals.size());
                sectors[wall]->portals.push_back(index);
                sectors[wall + 1]->portals.push_back(index);
                xray::render::r5::R5LevelPortal& portal = portals.emplace_back();
                portal.sector_front = static_cast<u16>(wall);
                portal.sector_back = static_cast<u16>(wall + 1);
                for (const auto& [x, y] : {std::array{left, bottom}, std::array{left, top},
                         std::array{right, top}, std::array{right, bottom}})
                    portal.vertices.push_back(Fvector().set(x, y, z).add(origin));
                portal.plane.build(portal.vertices[0], Fvector().set(0.f, 0.f, -1.f));
                portal.sphere.P.set((left + right) / 2.f, (bottom + top) / 2.f, z).add(origin);
                portal.sphere.R = std::hypot(right - left, top - bottom) / 2.f + .01f;
            }
        }
    }

    // The number of views of each room.
    std::vector<int> look(const Fvector& position, const Fvector& direction, u32 room,
        const std::vector<u16>& portals_at_camera = {})
    {
        Fmatrix view;
        Fmatrix projection;
        Fmatrix transform;
        view.build_camera_dir(position, direction, Fvector().set(0.f, 1.f, 0.f));
        projection.build_projection(deg2rad(75.f), 9.f / 16.f, .1f, 200.f);
        transform.mul(projection, view);
        frustum.CreateFromMatrix(transform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
        std::array<float, 16> matrix;
        std::copy_n(&transform._11, matrix.size(), matrix.begin());
        occlusion.draw(matrix, {position.x, position.y, position.z}, .1f);
        complete = xray::render::r5::r5_visible_sectors({position, transform, frustum, room}, sectors,
            portals, portals_at_camera, occlusion, visible);
        std::vector<int> views(sectors.size());
        for (const auto& view_of_room : visible)
            ++views[view_of_room.sector];
        return views;
    }

    std::vector<std::unique_ptr<xray::render::r5::R5LevelSector>> sectors;
    std::vector<xray::render::r5::R5LevelPortal> portals;
    std::vector<xray::render::r5::R5VisibleSector> visible;
    xray::render::r5::R5Occlusion occlusion;
    CFrustum frustum;
    bool complete = false;
};

void portals_show_the_right_sectors()
{
    using Views = std::vector<int>;
    const Fvector ahead = Fvector().set(0.f, 0.f, 1.f);
    const Fvector back = Fvector().set(0.f, 0.f, -1.f);
    {
        // A window, two doors behind it, and a hatch that both doors show.
        Rooms house({{{-3.f, 3.f, 0.f, 3.f}}, {{-3.f, -1.f, 0.f, 3.f}, {1.f, 3.f, 0.f, 3.f}},
            {{-6.f, 6.f, 0.f, 3.f}}});
        const Fvector outside = Fvector().set(0.f, 1.5f, 2.f);
        require(house.look(outside, ahead, 0) == Views{1, 1, 2, 2} && house.complete,
            "the camera does not see all rooms through the window");
        require(house.look(outside, back, 0) == Views{1, 0, 0, 0}, "the camera sees rooms behind it");
        require(house.look(Fvector().set(20.f, 1.5f, 9.f), Fvector().set(-1.f, 0.f, .1f).normalize(), 0) ==
                Views{1, 1, 0, 0},
            "the camera sees through a wall");
        const Fvector inside = Fvector().set(0.f, 1.5f, 12.f);
        require(house.look(inside, back, 1) == Views{1, 1, 0, 0}, "no view out of the window");
        // Half a centimetre before the window, the picture can begin behind it.
        const Fvector at_window = Fvector().set(0.f, 1.5f, 9.998f);
        const Fvector along = Fvector().set(1.f, 0.f, .02f).normalize();
        require(house.look(at_window, along, 0, {0})[1] == 1 && house.look(at_window, back, 0, {0})[0] == 1,
            "a camera in the window loses a room");
        // The camera can count as inside a little too early.
        require(house.look(at_window, back, 1, {0}) == Views{1, 1, 0, 0},
            "a camera in the window does not see both sides");
        // A closed shutter.
        house.occlusion.load({{{{{-4.f, -1.f, 9.f}, {-4.f, 4.f, 9.f}, {4.f, 4.f, 9.f}}}, true},
            {{{{-4.f, -1.f, 9.f}, {4.f, 4.f, 9.f}, {4.f, -1.f, 9.f}}}, true}});
        require(house.look(outside, ahead, 0) == Views{1, 0, 0, 0}, "an occluder does not close a portal");
    }
    {
        // No portal leads to the last two sectors, which know only each other.
        Rooms lonely({{{-3.f, 3.f, 0.f, 3.f}}, {}, {{-3.f, 3.f, 0.f, 3.f}}});
        const Fvector outside = Fvector().set(0.f, 1.5f, 2.f);
        for (const Fvector& direction : {ahead, back})
        {
            const Views views = lonely.look(outside, direction, 0);
            require(views[2] == 1 && views[3] == 1, "a sector without a way to it is not drawn");
            // The whole picture, because nothing tells which part shows it.
            for (const auto& view : lonely.visible)
                require(view.sector < 2 || view.frustum.p_count == lonely.frustum.p_count,
                    "a sector without a way to it is not in the whole picture");
        }
        require(lonely.look(outside, back, 0)[1] == 0, "a room behind the camera is drawn");
        // From there, the others are the lonely ones.
        const Views views = lonely.look(Fvector().set(0.f, 1.5f, 22.f), ahead, 2);
        require(views == Views{1, 1, 1, 1}, "the two parts of a level do not see each other");
    }
    {
        // The second door leads out again, where the whole picture is searched already.
        Rooms passage({{{-3.f, 3.f, 0.f, 3.f}}, {{-3.f, 3.f, 0.f, 3.f}}});
        passage.portals[1].sector_back = 0;
        passage.sectors.pop_back();
        require(passage.look(Fvector().set(0.f, 1.5f, 2.f), ahead, 0) == Views{1, 1},
            "the sector of the camera has a second view");
    }
    {
        Rooms sieve({std::vector<Rooms::Opening>(600, {-1.f, 1.f, 0.f, 2.f})});
        sieve.look(Fvector().set(0.f, 1.f, 0.f), ahead, 0);
        require(!sieve.complete, "too many views are not reported");
    }

    // What a straight line from the camera reaches through the openings must be in a view.
    std::mt19937 random(11);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    int reached = 0, lamps = 0, useless = 0;
    for (int house = 0; house != 400; ++house)
    {
        std::vector<std::vector<Rooms::Opening>> walls(3);
        for (auto& wall : walls)
        {
            for (int opening = 0; opening != 3; ++opening)
            {
                const float x = between(-8.f, 8.f);
                const float y = between(-4.f, 4.f);
                wall.push_back({x, x + between(.02f, 6.f), y, y + between(.02f, 5.f)});
            }
        }
        const Fvector origin = house % 4 < 2 ? Fvector().set(0.f, 0.f, 0.f) :
            Fvector().set(-713.3f, 21.7f, 642.9f);
        Rooms rooms(walls, origin);
        // Often close to the first wall, where the view is flat.
        const float distance = house % 2 == 0 ? between(.001f, .5f) : between(.5f, 9.f);
        const Fvector camera = Fvector().set(between(-8.f, 8.f), between(-4.f, 4.f), 10.f - distance);
        const Fvector direction =
            Fvector().set(between(-1.f, 1.f), between(-.5f, .5f), between(.05f, 1.f)).normalize();
        std::vector<u16> near_portals;
        for (u16 index = 0; distance < .25f && index != 3; ++index)
            near_portals.push_back(index);
        rooms.look(Fvector(camera).add(origin), direction, 0, near_portals);
        for (int sample = 0; sample != 3000; ++sample)
        {
            const u32 room = 1 + sample % 3;
            Fvector target = Fvector().set(
                between(-25.f, 25.f), between(-12.f, 12.f), 10.f * static_cast<float>(room) + between(.01f, 9.9f));
            bool open = true;
            for (u32 wall = 0; open && wall != room; ++wall)
            {
                const float part = (10.f * static_cast<float>(wall + 1) - camera.z) / (target.z - camera.z);
                const float x = camera.x + (target.x - camera.x) * part;
                const float y = camera.y + (target.y - camera.y) * part;
                open = std::ranges::any_of(walls[wall], [&](const Rooms::Opening& opening) {
                    return x >= opening[0] && x <= opening[1] && y >= opening[2] && y <= opening[3]; });
            }
            target.add(origin);
            if (!open || !rooms.frustum.testSphere_dirty(target, .001f))
                continue;
            ++reached;
            require(std::ranges::any_of(rooms.visible, [&](const auto& view) {
                    return view.sector == room && view.frustum.testSphere_dirty(target, .001f); }),
                "house " + std::to_string(house) + ": a visible point is in no view");
            // A lamp anywhere, also behind the walls, that just reaches the point.
            Fsphere light;
            light.R = between(.1f, 12.f);
            const Fvector away =
                Fvector().set(between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f)).normalize_safe();
            light.P.mad(target, away, light.R * between(0.f, 1.f));
            require(xray::render::r5::r5_lights_visible_sector(light, 0.f, rooms.sectors, rooms.visible),
                "house " + std::to_string(house) + ": a lamp is missing whose light is visible");
        }
        for (int lamp = 0; lamp != 20; ++lamp)
        {
            Fsphere light;
            light.R = between(1.f, 6.f);
            light.P.set(between(-30.f, 30.f), between(-15.f, 15.f), between(0.f, 40.f)).add(origin);
            ++lamps;
            useless += !xray::render::r5::r5_lights_visible_sector(light, 0.f, rooms.sectors, rooms.visible);
        }
    }
    std::printf("portals: %d visible points, %d of %d lamps light nothing visible\n", reached, useless, lamps);
    require(reached > 5000, "the houses show too little");
    require(useless * 2 > lamps, "too few lamps are left out");
}
} // namespace r5_level_loading_tests

int R5LevelLoadingTests(int argument_count, char** arguments)
{
    using namespace r5_level_loading_tests;

    if (!has_vulkan_device())
    {
        std::puts("r5 level loading: skipped, no Vulkan device");
        return 77;
    }
#if defined(_WIN32)
    // Only here: on Linux, a missing extension is an error of the driver.
    if (!has_headless_surface())
    {
        std::puts("r5 level loading: skipped, no VK_EXT_headless_surface");
        return 77;
    }
#endif
    portals_show_the_right_sectors();
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    const bool stock = argument_count > 2;
    if (!stock)
    {
        std::filesystem::remove_all("r5_level_loading");
        save_game("r5_level_loading/");
        std::filesystem::current_path("r5_level_loading");
    }
    Core._initialize("r5_level_loading", on_log, TRUE, stock ? arguments[1] : "fsgame.ltx");
    string_path settings;
    FS.update_path(settings, "$game_config$", "system.ltx");
    pSettings = xr_new<CInifile>(settings, TRUE);
    g_SpatialSpace = xr_new<ISpatial_DB>();
    Fbox bounds;
    bounds.set(-1000.f, -1000.f, -1000.f, 1000.f, 1000.f, 1000.f);
    g_SpatialSpace->initialize(bounds);

    Renderer renderer;
    Device.Statistic = xr_new<CStats>();
    if (!stock)
    {
        the_shaders_of_the_game_are_ready_before_its_graph(renderer);
        damaged_parts_do_not_cost_the_level(renderer);
        equal_visuals_share_their_geometry(renderer);
        leaves_with_two_sides_are_found(renderer);
        a_level_releases_the_textures_of_the_last_one(renderer);
        a_level_is_ready_when_all_is_there(renderer);
        animated_models_get_their_mesh_when_they_are_seen(renderer);
        occluders_hide_what_is_behind_them(renderer);
        an_empty_cutout_is_not_drawn(renderer);
        leaves_in_the_wind_are_drawn_once(renderer);
        a_lamp_asks_for_the_walls_once(renderer);
        the_wind_moves_trees_into_the_view(renderer);
        a_lamp_keeps_the_same_walls_from_everywhere(renderer);
        a_lamp_that_lights_nothing_has_no_maps(renderer);
        grass_grows_beside_the_level(renderer);
        a_capture_is_a_complete_folder(renderer);
        the_interface_shows_old_textures();
        unknown_particles_do_not_end_the_game(renderer);
    }
    print_warnings = true;
    for (int argument = 2; stock && argument != argument_count; ++argument)
    {
        const std::size_t skipped = renderer.load(arguments[argument]);
        std::size_t visuals = 0;
        while (renderer.render.getVisual(static_cast<int>(visuals)))
            ++visuals;
        std::printf("%s: %zu visuals, %zu skipped\n", arguments[argument], visuals, skipped);
        std::fflush(stdout);
        renderer.render.level_Unload();
    }
    std::puts("r5 level loading: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
