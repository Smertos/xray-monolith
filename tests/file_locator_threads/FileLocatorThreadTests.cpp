// The renderer reads textures in two threads while the main thread writes saves
// and logs. Run it in a ThreadSanitizer build to find any unguarded access.
#include "stdafx.h"
#include "rt_compressor.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "../../src/xrGame/Actor_Flags.h"

// xrCore refers to these symbols of the engine executable and of the game.
enum Console_mark : int;
Flags32 psActorFlags = {};
XRCORE_API u32 build_id = 0;
XRCORE_API LPCSTR build_date = "";
bool is_console_mark(Console_mark) { return false; }
xr_string get_modded_exes_version_string() { return "0"; }
LPCSTR get_modded_exes_name() { return "xrCore tests"; }

namespace
{
namespace fs = std::filesystem;

constexpr int FilesPerKind = 16;

void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::cerr << "FAIL: " << message << std::endl;
    std::_Exit(EXIT_FAILURE);
}

std::string content_of(int index)
{
    std::string content;
    for (int line = 0; line != 200 + index * 40; ++line)
        content += "texture " + std::to_string(index) + " line " + std::to_string(line % 7) + '\n';
    return content;
}

template <typename T>
void append(std::string& output, T value)
{
    output.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

// An archive with stored files (even numbers) and compressed ones (odd).
std::string make_archive()
{
    const std::string header =
        "[header]\r\nauto_load = true\r\nentry_point = gamedata\r\n";
    std::string archive;
    append<u32>(archive, CFS_HeaderChunkID);
    append<u32>(archive, static_cast<u32>(header.size()));
    archive += header;
    append<u32>(archive, 0);
    append<u32>(archive, 0); // the size of the data, set below
    const std::size_t data = archive.size();
    std::string index;
    for (int file = 0; file != FilesPerKind; ++file)
    {
        const std::string content = content_of(file);
        std::string packed = content;
        if (file % 2 != 0)
        {
            packed.resize(rtc_csize(static_cast<u32>(content.size())));
            packed.resize(rtc_compress(packed.data(), static_cast<u32>(packed.size()),
                content.data(), static_cast<u32>(content.size())));
        }
        const std::string name = "packed\\file_" + std::to_string(file) + ".dds";
        append<u16>(index, static_cast<u16>(name.size() + 4 * sizeof(u32)));
        append<u32>(index, static_cast<u32>(content.size()));
        append<u32>(index, static_cast<u32>(packed.size()));
        append<u32>(index, 0);
        index += name;
        append<u32>(index, static_cast<u32>(archive.size()));
        archive += packed;
    }
    const u32 data_size = static_cast<u32>(archive.size() - data);
    archive.replace(data - sizeof(u32), sizeof(u32), reinterpret_cast<const char*>(&data_size), sizeof(u32));
    append<u32>(archive, 1);
    append<u32>(archive, static_cast<u32>(index.size()));
    return archive + index;
}

void write_native(const fs::path& path, const std::string& content)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << content;
}

void read_and_check(LPCSTR kind, int file)
{
    const std::string name = std::string(kind) + "\\file_" + std::to_string(file) + ".dds";
    IReader* reader = FS.r_open("$game_data$", name.c_str());
    require(reader != nullptr, "cannot open " + name);
    const std::string content = content_of(file);
    require(reader->length() == static_cast<int>(content.size()) &&
            std::memcmp(reader->pointer(), content.data(), content.size()) == 0,
        "wrong content of " + name);
    FS.r_close(reader);
}

void write_file(const std::string& name)
{
    IWriter* writer = FS.w_open("$game_saves$", name.c_str());
    require(writer && writer->valid(), "cannot write " + name);
    writer->w_string(name.c_str());
    FS.w_close(writer);
}

std::string save_path(const std::string& name)
{
    string_path path;
    FS.update_path(path, "$game_saves$", name.c_str());
    return path;
}

// Adds, replaces, renames and removes index entries around those in use.
void write_saves(int round)
{
    const std::string number = std::to_string(round);
    write_file("autosave.tmp");
    FS.file_rename(save_path("autosave.tmp").c_str(), save_path("autosave.scop").c_str());
    write_file("save_" + number + ".scop");
    require(FS.exist("$game_saves$", ("save_" + number + ".scop").c_str()) != nullptr,
        "a new save is not in the index");
    if (round >= 8)
    {
        const std::string old = "save_" + std::to_string(round - 8) + ".scop";
        FS.file_delete("$game_saves$", old.c_str());
        require(!FS.exist("$game_saves$", old.c_str()), "a deleted save is still in the index");
    }
    Msg("saved %d", round);
    FlushLog();
}

void readers_and_a_writer_share_the_locator(int rounds)
{
    std::atomic_bool stop{false};
    std::array<std::thread, 2> readers;
    std::array<std::atomic_int, 2> reads = {};
    for (int index = 0; index != 2; ++index)
        readers[index] = std::thread([&stop, &reads, index] {
            // Each thread has its own files, like the texture workers.
            for (int file = index * FilesPerKind / 2; !stop;)
            {
                read_and_check("loose", file);
                read_and_check("packed", file);
                ++reads[index];
                file = index * FilesPerKind / 2 + (file + 1) % (FilesPerKind / 2);
            }
        });
    for (int round = 0; round < rounds || reads[0] < rounds || reads[1] < rounds; ++round)
        write_saves(round);
    stop = true;
    for (std::thread& reader : readers)
        reader.join();
}

// A prefetch thread closes its wake-up event as soon as it has been signalled.
void a_waiter_may_close_the_event()
{
    for (int round = 0; round != 2000; ++round)
    {
        HANDLE event = CreateEvent(nullptr, TRUE, FALSE, nullptr);
        std::thread waiter([event] {
            WaitForSingleObject(event, INFINITE);
            CloseHandle(event);
        });
        SetEvent(event);
        waiter.join();
    }
}

void report_open_cost()
{
    using clock = std::chrono::steady_clock;
    constexpr int Lookups = 200000;
    const clock::time_point start = clock::now();
    for (int index = 0; index != Lookups; ++index)
        FS.exist("$game_data$", "packed\\file_3.dds");
    const auto elapsed = std::chrono::duration<double, std::nano>(clock::now() - start);
    std::cout << "one lookup takes " << elapsed.count() / Lookups << " ns" << std::endl;
}
} // namespace

int main()
{
    const fs::path root = fs::temp_directory_path() /
        ("xray_locator " + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    require(fs::create_directory(root), "cannot create a temporary directory");
    fs::current_path(root);
    fs::create_directories(root / "appdata/logs");
    fs::create_directories(root / "appdata/savedgames");
    write_native(root / "fsgame.ltx",
        "$game_data$ = true| true| $fs_root$| gamedata\\\n"
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $app_data_root$| logs\\\n"
        "$game_saves$ = true| false| $app_data_root$| savedgames\\\n");
    for (int file = 0; file != FilesPerKind; ++file)
        write_native(root / ("gamedata/loose/file_" + std::to_string(file) + ".dds"), content_of(file));
    rtc_initialize();
    write_native(root / "gamedata/textures.db0", make_archive());

    Core._initialize("FileLocatorThreadTests", nullptr, TRUE, "fsgame.ltx");
    readers_and_a_writer_share_the_locator(300);
    FS.m_Flags.set(CLocatorAPI::flDumpFileActivity, TRUE);
    readers_and_a_writer_share_the_locator(50);
    FS.m_Flags.set(CLocatorAPI::flDumpFileActivity, FALSE);
    a_waiter_may_close_the_event();
    report_open_cost();

    fs::current_path("/");
    std::error_code still_open; // Windows keeps the archive and the log until the process ends.
    fs::remove_all(root, still_open);
    std::cout << "file locator thread tests passed" << std::endl;
    // Engine teardown is not part of this test.
    std::_Exit(EXIT_SUCCESS);
}
