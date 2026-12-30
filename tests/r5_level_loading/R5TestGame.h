#pragma once

// The files of a small game, for tests that start the renderer.
#include "Properties.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace r5_test_game
{
template <typename Function>
inline void chunk(CMemoryWriter& writer, u32 id, const Function& write)
{
    writer.open_chunk(id);
    write();
    writer.close_chunk();
}

inline void save(const std::string& path, CMemoryWriter& writer)
{
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(writer.pointer()), writer.size());
}

inline void save(const std::string& path, const std::string& text)
{
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// One pixel, 32 bits.
inline void save_texture(const std::string& path, u32 pixel = 0xffffffff)
{
    CMemoryWriter dds;
    dds.w("DDS ", 4);
    const u32 header[31] = {124, 0x100f, 1, 1, 4, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        32, 0x41, 0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000, 0x1000};
    dds.w(header, sizeof(header));
    dds.w_u32(pixel);
    save(path, dds);
}

// The blenders of a trunk and of leaves, which are all that R5 reads from this file.
inline void save_shader_library(const std::string& path)
{
    CMemoryWriter library;
    const auto tree = [&](const std::string& tree_name, bool uses_alpha) {
        const CLASS_ID type = MK_CLSID('D', '_', 'T', 'R', 'E', 'E', ' ', ' ');
        library.w(&type, sizeof(type));
        char name[128] = {};
        tree_name.copy(name, sizeof(name) - 1);
        library.w(name, sizeof(name));
        const char computer[32] = {};
        library.w(computer, sizeof(computer));
        library.w_u32(0);
        library.w_u16(1);
        library.w_u16(0);
        const auto property = [&](u32 id, std::size_t size, u8 first = 0) {
            library.w_u32(id);
            library.w_stringZ("");
            std::vector<u8> value(size);
            if (first != 0)
                value.front() = first;
            library.w(value.data(), static_cast<u32>(size));
        };
        property(xrPID_MARKER, 0);
        property(xrPID_INTEGER, sizeof(xrP_Integer));
        property(xrPID_BOOL, sizeof(xrP_BOOL));
        property(xrPID_MARKER, 0);
        property(xrPID_TEXTURE, sizeof(string64));
        property(xrPID_MATRIX, sizeof(string64));
        property(xrPID_BOOL, sizeof(xrP_BOOL), uses_alpha ? 1 : 0);
        property(xrPID_BOOL, sizeof(xrP_BOOL));
    };
    chunk(library, 2, [&] {
        chunk(library, 0, [&] { tree("trees\\test", false); });
        chunk(library, 1, [&] { tree("leaves\\test", true); });
    });
    save(path, library);
}

// What the renderer needs to start. The settings are more sections of system.ltx.
inline void save_basic_game(const std::string& root, const std::string& more_settings = {})
{
    save(root + "fsgame.ltx",
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $app_data_root$| logs\\\n"
        "$game_saves$ = true| false| $app_data_root$| savedgames\\\n"
        "$screenshots$ = true| false| $app_data_root$| screenshots\\\n"
        "$game_data$ = true| true| $fs_root$| gamedata\\\n"
        "$game_config$ = true| false| $game_data$| configs\\\n"
        "$game_levels$ = true| false| $game_data$| levels\\\n"
        "$game_meshes$ = true| true| $game_data$| meshes\\\n"
        "$game_shaders$ = true| true| $game_data$| shaders\\\n"
        "$game_textures$ = true| true| $game_data$| textures\\\n"
        "$level$ = false| false| $game_levels$\n");
    const std::string data = root + "gamedata/";
    std::string settings = "[string_table]\nfont_prefix = _en\n"
        "[ui_font_letterica18_russian]\nshader = hud\\font\ntexture = test_font\n[details]\n";
    for (const char* speed : {"normal", "fast"})
    {
        for (const char* value : {"amp1", "amp2", "rot1", "rot2", "speed"})
            settings += std::string("swing_") + speed + "_" + value + " = 1\n";
    }
    save(data + "configs/system.ltx", settings + more_settings);
    save_texture(data + "textures/test_font_en.dds");
    save(data + "textures/test_font_en.ini", "[font_size]\nheight = 8\nwidth = 8\ncpl = 16\n");
    save_shader_library(data + "shaders.xr");
    CMemoryWriter no_particles;
    chunk(no_particles, 1, [&] { no_particles.w_u16(1); });
    save(data + "particles.xr", no_particles);
    for (const char* texture : {"wall", "wall_nm", "tree", "test/test"})
        save_texture(data + "textures/" + texture + ".dds");
    std::filesystem::copy(XRAY_TEST_SHADERS, data + "shaders",
        std::filesystem::copy_options::recursive);
}
} // namespace r5_test_game
