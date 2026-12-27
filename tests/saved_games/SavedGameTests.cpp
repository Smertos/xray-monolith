// Saves games with the real storage manager and a script that writes its half of
// the save as the game's alife_storage_manager.script does. An older save must
// survive everything that can go wrong.
#include "pch_script.h"

#include "ai_space.h"
#include "alife_object_registry.h"
#include "alife_registry_container.h"
#include "alife_simulator_header.h"
#include "alife_spawn_registry.h"
#include "alife_storage_manager.h"
#include "alife_time_manager.h"
#include "saved_game_wrapper.h"
#include "script_engine.h"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

extern void setup_luabind_allocator();
extern string_path g_last_saved_game;

namespace saved_game_tests
{
namespace fs = std::filesystem;

template <auto Member>
struct RevealScripts
{
    friend void set_script_engine(CAI_Space& space, CScriptEngine* engine) { space.*Member = engine; }
};
void set_script_engine(CAI_Space& space, CScriptEngine* engine);
template struct RevealScripts<&CAI_Space::m_script_engine>;

void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

struct Storage : CALifeStorageManager
{
    Storage() : CALifeSimulatorBase(nullptr, "alife"), CALifeStorageManager(nullptr, "alife")
    {
        m_header = xr_new<CALifeSimulatorHeader>("alife");
        m_time_manager = xr_new<CALifeTimeManager>("alife");
        m_spawns = xr_new<CALifeSpawnRegistry>("alife");
        m_objects = xr_new<CALifeObjectRegistry>("alife");
        m_registry_container = xr_new<CALifeRegistryContainer>();
    }
    void setup_simulator(CSE_ALifeObject*) override {}
};

fs::path root;
Storage* storage = nullptr;

fs::path saved(const std::string& file) { return root / "saves" / file; }

std::string read(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void write(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

// Also tells the file locator about the new size
void write_save(const char* name, const std::string& text)
{
    string_path path;
    CSavedGameWrapper::saved_game_full_name(name, path);
    require(FS.file_replace(path, text.data(), static_cast<u32>(text.size())), "cannot write a test file");
}

void set_script_data(const char* text)
{
    lua_State* lua = ai().script_engine().lua();
    lua_pushstring(lua, text);
    lua_setglobal(lua, "script_data");
}

void require_no_other_files(const char* place)
{
    for (const auto& entry : fs::directory_iterator(root / "saves"))
    {
        const std::string extension = entry.path().extension().string();
        require(extension == ".scop" || extension == ".scoc",
            std::string(place) + ": a file is left: " + entry.path().string());
    }
}

void a_game_is_saved()
{
    set_script_data("one");
    require(storage->save("Quick", true) && !storage->save_failed(), "the game was not saved");
    require(CSavedGameWrapper::valid_saved_game("quick"), "the saved game is not valid");
    require(read(saved("quick.scoc")) == "one", "the data of the scripts is missing");
    require(!std::strcmp(g_last_saved_game, "Quick"), "the last saved game has another name");
    require_no_other_files("save");

    // The format of the original game
    const std::string file = read(saved("quick.scop"));
    u32 header[3];
    require(file.size() > sizeof(header), "the file is too short");
    std::memcpy(header, file.data(), sizeof(header));
    require(header[0] == u32(-1) && header[1] == ALIFE_VERSION, "the file has another header");
    xr_vector<u8> data(header[2]);
    require(rtc_decompress(data.data(), header[2], file.data() + sizeof(header),
                static_cast<u32>(file.size() - sizeof(header))) == header[2],
        "the file has another content");
    IReader reader(data.data(), static_cast<int>(data.size()));
    require(reader.find_chunk(ALIFE_CHUNK_DATA) != 0, "the file has no version chunk");

    set_script_data("again");
    require(storage->save(nullptr, true), "the last name was not used again");
    require(read(saved("quick.scoc")) == "again", "the save without a name went elsewhere");
}

// Runs a save that must fail and checks that the older one is still there.
template <typename Prepare, typename Restore>
void failed_save_keeps_the_old_one(const char* place, Prepare prepare, Restore restore)
{
    const std::string engine_data = read(saved("quick.scop"));
    const std::string script_data = read(saved("quick.scoc"));
    set_script_data("new");
    prepare();
    const bool result = storage->save("quick", true);
    restore();
    require(!result && storage->save_failed(), std::string(place) + ": the save did not fail");
    require(read(saved("quick.scop")) == engine_data, std::string(place) + ": the old save is damaged");
    require(read(saved("quick.scoc")) == script_data, std::string(place) + ": the old script data is damaged");
}

void a_full_disk_keeps_the_old_save()
{
    // The three bytes of the scripts still fit, and the file of the engine does not.
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit normal;
    getrlimit(RLIMIT_FSIZE, &normal);
    failed_save_keeps_the_old_one("full disk",
        [&] {
            const rlimit full = {8, normal.rlim_max};
            setrlimit(RLIMIT_FSIZE, &full);
        },
        [&] { setrlimit(RLIMIT_FSIZE, &normal); });
    require_no_other_files("full disk");
}

void a_folder_in_the_way_keeps_the_old_save()
{
    const fs::path blocker = saved("quick.scop.tmp");
    failed_save_keeps_the_old_one("no new file", [&] { fs::create_directory(blocker); }, [&] { fs::remove(blocker); });
    require_no_other_files("no new file");
}

void a_protected_save_is_not_replaced()
{
    if (geteuid() == 0)
        return; // may write everything
    failed_save_keeps_the_old_one("protected file",
        [] { fs::permissions(saved("quick.scop"), fs::perms::owner_read); },
        [] { fs::permissions(saved("quick.scop"), fs::perms::owner_read | fs::perms::owner_write); });
    require_no_other_files("protected file");
}

void a_bad_name_is_refused()
{
    const std::string name(sizeof(string_path), 'x');
    require(!storage->save(name.c_str(), true), "a name that is too long was accepted");
    require(!storage->load(name.c_str()), "a name that is too long was loaded");
    require(!std::strcmp(g_last_saved_game, "Quick"), "a failed save became the last one");
}

void a_crash_during_a_save_keeps_the_old_one()
{
    const std::string engine_data = read(saved("quick.scop"));
    const std::string script_data = read(saved("quick.scoc"));
    const pid_t child = fork();
    if (child == 0)
    {
        set_script_data("crash");
        storage->save("quick", true);
        std::_Exit(0); // not reached
    }
    int status = 0;
    waitpid(child, &status, 0);
    require(WIFEXITED(status) && WEXITSTATUS(status) == 42, "the test did not stop during a save");
    require(read(saved("quick.scoc")) == "crash", "the test stopped too early");

    CSavedScriptData repaired("quick.scop");
    require(read(saved("quick.scop")) == engine_data, "crash: the old save is damaged");
    require(read(saved("quick.scoc")) == script_data, "crash: the old script data is damaged");
    require_no_other_files("crash");

    // After both files were written, the new ones are right.
    write(saved("quick.scoc.bak"), "older");
    fs::last_write_time(saved("quick.scoc"), fs::last_write_time(saved("quick.scop")) - std::chrono::seconds(1));
    CSavedScriptData finished("quick.scop");
    require(read(saved("quick.scoc")) == script_data, "a finished save was undone");
    require_no_other_files("finished save");
}

void damaged_saves_are_refused()
{
    const std::string good = read(saved("quick.scop"));
    const auto refused = [](const std::string& text, const std::string& what) {
        write_save("damaged", text);
        require(!CSavedGameWrapper::valid_saved_game("damaged"), "accepted: " + what);
        const CSavedGameWrapper wrapper("damaged"); // the load dialog
        require(!*wrapper.level_name(), "a damaged save has a level");
    };
    for (std::size_t length = 0; length < good.size(); length += length < 16 ? 1 : 7)
        refused(good.substr(0, length), "the first " + std::to_string(length) + " bytes");
    const auto with_number = [&](std::size_t index, u32 value) {
        std::string text = good;
        std::memcpy(text.data() + index * sizeof(u32), &value, sizeof(value));
        return text;
    };
    u32 size;
    std::memcpy(&size, good.data() + 2 * sizeof(u32), sizeof(size));
    for (const u32 value : {0u, size - 1, size + 1, 0x7fffffffu, 0xffffffffu})
        refused(with_number(2, value), "the size " + std::to_string(value));
    refused(with_number(0, 0), "another kind of file");
    refused(with_number(1, ALIFE_VERSION - 1), "an old version");
    refused(std::string(good.size(), '\0'), "a file of zeros");
    require(!CSavedGameWrapper::valid_saved_game("missing"), "accepted: a missing file");

    write_save("damaged", good);
    require(CSavedGameWrapper::valid_saved_game("damaged"), "the good file was refused");
}
} // namespace saved_game_tests

int SavedGameTests(int, char**)
{
    using namespace saved_game_tests;

    root = fs::temp_directory_path() / ("Saved Games " + std::to_string(getpid()));
    fs::create_directories(root / "saves");
    fs::create_directories(root / "gamedata");
    fs::create_directories(root / "configs");
    fs::create_directories(root / "scripts");
    fs::current_path(root);
    write("fsgame.ltx",
        "$game_data$ = true| true| $fs_root$| gamedata\\\n"
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $fs_root$| logs\\\n"
        "$game_config$ = true| false| $fs_root$| configs\\\n"
        "$game_scripts$ = true| false| $fs_root$| scripts\\\n"
        "$game_spawn$ = true| false| $fs_root$| spawns\\\n"
        "$game_saves$ = true| false| $fs_root$| saves\\\n");
    write("configs/script.ltx", "[common]\n");
    write("scripts/alife_storage_manager.script",
        "function CALifeStorageManager_before_save(fname)\n"
        "  local file = io.open(saves_path .. fname:sub(0,-6):lower() .. '.scoc', 'wb')\n"
        "  if not file then return end\n"
        "  file:write(script_data)  file:close()\n"
        "  if script_data == 'crash' then crash() end\n"
        "end\n");
    Core._initialize("saved_games", nullptr, TRUE, "fsgame.ltx");

    char settings[] = "[alife]\r\nstart_time = 10:00:00\r\nstart_date = 1.5.2012\r\ntime_factor = 1\r\n"
                      "normal_time_factor = 1\r\n[story_ids]\r\n[spawn_story_ids]\r\n";
    IReader reader(settings, static_cast<int>(sizeof(settings) - 1));
    pSettings = pGameIni = xr_new<CInifile>(&reader, "test");

    setup_luabind_allocator();
    g_ai_space = xr_new<CAI_Space>();
    CScriptEngine* engine = xr_new<CScriptEngine>();
    set_script_engine(*g_ai_space, engine);
    engine->init();
    lua_pushstring(engine->lua(), (root.string() + "/saves/").c_str());
    lua_setglobal(engine->lua(), "saves_path");

    lua_register(engine->lua(), "crash", [](lua_State*) -> int { std::_Exit(42); });

    storage = xr_new<Storage>();
    a_game_is_saved();
    a_full_disk_keeps_the_old_save();
    a_folder_in_the_way_keeps_the_old_save();
    a_protected_save_is_not_replaced();
    a_bad_name_is_refused();
    a_crash_during_a_save_keeps_the_old_one();
    damaged_saves_are_refused();
    fs::current_path("/");
    fs::remove_all(root);
    std::puts("saved games: ok");
    std::fflush(stdout);
    std::_Exit(EXIT_SUCCESS);
}
