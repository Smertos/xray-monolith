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
#include "R5RenderDeviceRender.h"
#include "R5RenderInterface.h"
#include "R5SkeletalVisual.h"
#include "xrCDB/ISpatial.h"
#include "Properties.h"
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
#include <string>
#include <string_view>
#include <vector>

namespace r5_level_loading_tests
{
std::vector<std::string> warnings;
std::vector<std::string> texture_reports;
bool print_warnings = false;

void on_log(LPCSTR line)
{
    if (line && std::string_view(line).starts_with("* R5 texture"))
        texture_reports.push_back(line);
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

template <typename Function>
void chunk(CMemoryWriter& writer, u32 id, const Function& write)
{
    writer.open_chunk(id);
    write();
    writer.close_chunk();
}

void save(const std::string& path, CMemoryWriter& writer)
{
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(writer.pointer()), writer.size());
}

void save(const std::string& path, const std::string& text)
{
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// One white pixel, 32 bits.
void save_texture(const std::string& path)
{
    CMemoryWriter dds;
    dds.w("DDS ", 4);
    const u32 header[31] = {124, 0x100f, 1, 1, 4, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        32, 0x41, 0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000, 0x1000};
    dds.w(header, sizeof(header));
    dds.w_u32(0xffffffff);
    save(path, dds);
}

// The blender of a tree, which is all that R5 reads from this file.
void save_shader_library(const std::string& path)
{
    CMemoryWriter library;
    chunk(library, 2, [&] {
        chunk(library, 0, [&] {
            const CLASS_ID type = MK_CLSID('D', '_', 'T', 'R', 'E', 'E', ' ', ' ');
            library.w(&type, sizeof(type));
            char name[128] = "trees\\test";
            library.w(name, sizeof(name));
            const char computer[32] = {};
            library.w(computer, sizeof(computer));
            library.w_u32(0);
            library.w_u16(1);
            library.w_u16(0);
            const auto property = [&](u32 id, std::size_t size) {
                library.w_u32(id);
                library.w_stringZ("");
                const std::vector<u8> value(size);
                library.w(value.data(), static_cast<u32>(size));
            };
            property(xrPID_MARKER, 0);
            property(xrPID_INTEGER, sizeof(xrP_Integer));
            property(xrPID_BOOL, sizeof(xrP_BOOL));
            property(xrPID_MARKER, 0);
            property(xrPID_TEXTURE, sizeof(string64));
            property(xrPID_MATRIX, sizeof(string64));
            property(xrPID_BOOL, sizeof(xrP_BOOL));
            property(xrPID_BOOL, sizeof(xrP_BOOL));
        });
    });
    save(path, library);
}

enum VertexBuffer : u32
{
    Walls,
    Unsupported,
    Trees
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
    const auto vertices = [&](u32 count, u32 words_after_position) {
        geometry.w_u32(count);
        for (u32 vertex = 0; vertex != count; ++vertex)
        {
            geometry.w_float(vertex % 3 == 1 ? 1.f : 0.f);
            geometry.w_float(vertex % 3 == 2 ? 1.f : 0.f);
            // The last wall vertex, which nothing uses.
            geometry.w_float(vertex == 7 ? std::numeric_limits<float>::quiet_NaN() : 0.f);
            for (u32 word = 0; word != words_after_position; ++word)
                geometry.w_u32(0x808080);
        }
    };
    chunk(geometry, fsL_VB, [&] {
        geometry.w_u32(3);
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
    });
    chunk(geometry, fsL_IB, [&] {
        // The trees have only three vertices and use only the first triangle.
        const u16 indices[] = {0, 1, 2, 4, 5, 6};
        geometry.w_u32(1);
        geometry.w_u32(static_cast<u32>(std::size(indices)));
        geometry.w(indices, sizeof(indices));
    });
    chunk(geometry, fsL_SWIS, [&] {
        geometry.w_u32(1);
        for (int reserved = 0; reserved != 4; ++reserved)
            geometry.w_u32(0);
        FSlideWindow window = {};
        window.num_tris = 1;
        window.num_verts = 3;
        geometry.w_u32(1);
        geometry.w(&window, sizeof(window));
    });
    save(path, geometry);
}

enum Shader : u16
{
    None,
    Wall,
    Tree,
    Glass,
    TreeWithoutTexture
};

struct Visual
{
    u8 type;
    u16 shader;
    u32 vertex_buffer = Walls;
    u32 vertex_count = 0;
    u32 first_index = 0;
    std::vector<u32> children = {};
    // Empty for a visual that must be loaded.
    const char* defect = "";
    float radius = 1.f;
    u8 version = xrOGF_FormatVersion;
};

const std::vector<Visual>& visuals()
{
    static const std::vector<Visual> list = {
        // Contains itself and a visual that does not exist.
        {MT_HIERRARHY, None, Walls, 0, 0, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 99}},
        {MT_NORMAL, Wall, Walls, 3, 0},
        {MT_NORMAL, Wall, Walls, 7, 3},
        {MT_TREE_ST, Tree, Trees, 3, 0},
        {MT_TREE_PM, Tree, Trees, 3, 0},
        // As in the stock levels l05_bar and l10_radar.
        {MT_LOD, Wall, Walls, 0, 0, {3}, "", 0.f},
        {MT_TREE_ST, Glass, Trees, 3, 0, {}, "not a normal tree"},
        {MT_TREE_ST, TreeWithoutTexture, Trees, 3, 0, {}, "the texture of the tree is missing"},
        {MT_TREE_ST, Tree, Trees, 3, 3, {}, "its triangles are invalid"},
        {MT_NORMAL, Wall, Unsupported, 3, 0, {}, "its geometry is outside the buffer"},
        {MT_NORMAL, Wall, 77, 3, 0, {}, "its buffer does not exist"},
        {200, Wall, Walls, 3, 0, {}, "unknown type"},
        {MT_NORMAL, Wall, Walls, 3, 0, {}, "unknown version", 1.f, 1},
        {MT_NORMAL, Wall, Walls, 3, 0},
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
            for (u32 value : {visual.vertex_buffer, 0u, visual.vertex_count, 0u,
                     visual.first_index, 3u})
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
        chunk(level, OGF_SWICONTAINER, [&] { level.w_u32(0); });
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
        level.w_u32(5);
        for (LPCSTR name : {"", "default/wall", "trees\\test/tree", "models\\window/wall",
                 "trees\\test/missing"})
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
void save_details(const std::string& path)
{
    CMemoryWriter details;
    chunk(details, 0, [&] {
        for (u32 value : {3u, 2u, 0u, 0u, 1u, 1u}) // version, models, offset, size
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
        details.w(slot, sizeof(slot));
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

void save_game(const std::string& root)
{
    save(root + "fsgame.ltx",
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $app_data_root$| logs\\\n"
        "$game_data$ = true| true| $fs_root$| gamedata\\\n"
        "$game_config$ = true| false| $game_data$| configs\\\n"
        "$game_levels$ = true| false| $game_data$| levels\\\n"
        "$game_meshes$ = true| true| $game_data$| meshes\\\n"
        "$game_shaders$ = true| true| $game_data$| shaders\\\n"
        "$game_textures$ = true| true| $game_data$| textures\\\n"
        "$level$ = false| false| $game_levels$\n");
    const std::string data = root + "gamedata/";
    std::string settings = "[details]\n";
    for (const char* speed : {"normal", "fast"})
    {
        for (const char* value : {"amp1", "amp2", "rot1", "rot2", "speed"})
            settings += std::string("swing_") + speed + "_" + value + " = 1\n";
    }
    save(data + "configs/system.ltx", settings);
    save_shader_library(data + "shaders.xr");
    CMemoryWriter no_particles;
    chunk(no_particles, 1, [&] { no_particles.w_u16(1); });
    save(data + "particles.xr", no_particles);
    for (const char* texture : {"wall", "wall_nm", "tree", "test/test"})
        save_texture(data + "textures/" + texture + ".dds");
    std::filesystem::copy(XRAY_TEST_SHADERS, data + "shaders",
        std::filesystem::copy_options::recursive);
    // The renderer compiles these two shaders of the game for the UI, which this
    // test does not draw.
    save(data + "shaders/r3/stub_notransform_t.vs", "float4 main() : SV_Position { return 0; }\n");
    save(data + "shaders/r3/stub_default.ps", "float4 main() : SV_Target { return 0; }\n");
    save_small_levels(data);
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

std::string read_text(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    require(file.good(), path.string() + " was not written");
    return {std::istreambuf_iterator<char>(file), {}};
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
             "\"memory_mb\": {", "\"draws\": [", "\"file\": \"final.png\""})
        require(json.find(member) != std::string::npos, std::string("the capture has no ") + member);
    require(log.find("* opened <game>/db for <user>") != std::string::npos, "the last log lines are missing");
    require((json + log).find(game) == std::string::npos, "the capture names the folder of the game");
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
    if (!stock)
    {
        damaged_parts_do_not_cost_the_level(renderer);
        a_level_releases_the_textures_of_the_last_one(renderer);
        animated_models_get_their_mesh_when_they_are_seen(renderer);
        a_capture_is_a_complete_folder(renderer);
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
