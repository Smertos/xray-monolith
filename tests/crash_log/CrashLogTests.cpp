// Each case crashes in a process of its own. The player must always find the last
// lines and the reason in the log.
#include "stdafx.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>

#include <unistd.h>
#if !defined(_WIN32)
#include <sys/resource.h>
#include <sys/wait.h>
#endif

extern LPCSTR log_name();

namespace crash_saving
{
extern void (*save_impl)();
}

namespace crash_log_tests
{
namespace fs = std::filesystem;

std::string failures;

void check(bool condition, const std::string& message)
{
    if (!condition)
        failures += "FAIL: " + message + "\n";
}

struct Result
{
    std::string log;

    bool has(const std::string& text) const { return log.find(text) != std::string::npos; }
    std::size_t at(const char* text) const { return log.find(text); }
    int stack_frames() const
    {
        int count = 0;
        for (std::size_t at = log.find("[0x"); at != std::string::npos; at = log.find("[0x", at + 1))
            ++count;
        return count;
    }
};

constexpr int hang = 99;

[[noreturn]] void wait_forever()
{
    for (;;)
        usleep(100000);
}

// Runs in a process of its own.
void run_game(const std::string& folder, void (*scenario)())
{
#if !defined(_WIN32)
    const rlimit none = {0, 0};
    setrlimit(RLIMIT_CORE, &none);
#endif
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(20));
        std::_Exit(hang);
    }).detach();
    fs::current_path(folder);
    Debug._initialize(false);
    Core._initialize("crash_log", nullptr, TRUE, "fsgame.ltx");
    Msg("line in the file");
    FlushLog();
    Msg("line only in memory");
    scenario();
}

Result crash(const char* name, const char* expected_reason)
{
    const fs::path root = fs::temp_directory_path() / ("CrashLog" + std::to_string(getpid()) + name);
    fs::create_directories(root / "gamedata");
    std::ofstream(root / "fsgame.ltx") << "$game_data$ = true| true| $fs_root$| gamedata\\\n"
                                         "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
                                         "$logs$ = true| false| $app_data_root$| logs\\\n";
    char program[1024] = {};
    (void)!readlink("/proc/self/exe", program, sizeof(program) - 1);
    fs::path native = program;
    const std::string command =
        native.make_preferred().string() + " CrashLogTests " + name + " " + root.string();
    int status = std::system(command.c_str());
#if !defined(_WIN32)
    status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
#endif
    check(status != hang, std::string(name) + ": the crashed game hangs");
    check(status != 0, std::string(name) + ": the game did not crash");

    Result result;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(root / "appdata/logs", error))
    {
        if (entry.path().extension() != ".log")
            continue;
        std::ifstream file(entry.path(), std::ios::binary);
        result.log.assign(std::istreambuf_iterator<char>(file), {});
    }
    check(result.has("line in the file"), std::string(name) + ": the older lines are lost");
    check(result.has("line only in memory"), std::string(name) + ": the last lines are lost");
    check(result.has(expected_reason), std::string(name) + ": the reason is missing");
    if (failures.empty())
        fs::remove_all(root);
    else
        failures += "log: " + result.log + "\n";
    return result;
}

volatile int* nowhere = nullptr;

// Written so that no optimizer turns the recursion into a loop.
[[gnu::noinline]] int overflow(int depth)
{
    volatile char frame[6000];
    frame[depth % sizeof(frame)] = static_cast<char>(depth);
    if (depth < 0)
        return 0;
    return overflow(depth + 1) + frame[(depth * 7) % sizeof(frame)];
}

std::atomic<bool> lock_is_taken = false;

void crash_while_another_thread_writes_the_log()
{
    SetLogCB([](LPCSTR) {
        lock_is_taken = true;
        wait_forever();
    });
    std::thread([] { Msg("written while the lock is taken"); }).detach();
    while (!lock_is_taken)
        usleep(1000);
    *nowhere = 1;
}

void fail_an_assertion()
{
    crash_saving::save_impl = [] {
        Msg("the crash save runs");
        *nowhere = 1; // An error during the save must not hide the first one.
    };
    R_ASSERT2(false, "the reason");
}

void fail_an_assertion_on_another_thread()
{
    crash_saving::save_impl = [] { Msg("the crash save runs"); };
    std::thread([] { R_ASSERT2(false, "the reason"); }).join();
}

void find_damaged_memory()
{
    crash_saving::save_impl = [] { Msg("the crash save runs"); };
    R_ASSERT2(false, "CorePanic: a test");
}

void write_more_than_the_memory_keeps()
{
    for (int line = 0; line != 5000; ++line)
        Msg("a line that is long enough to fill the memory: %d", line);
    Msg("line only in memory");
    *nowhere = 1;
}

void write_in_parts()
{
    Msg("first");
    Msg("again");
    FlushLog();
    // Only what is new may be written.
    string_path path;
    FS.update_path(path, "$logs$", log_name());
    std::fstream file(static_cast<const char*>(native_path(path)), std::ios::in | std::ios::out | std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(file), {});
    file.clear();
    file.seekp(static_cast<std::streamoff>(text.find("first\r\n")));
    file << "FIRST";
    file.close();
    Msg("again");
    FlushLog();
    FlushLog();
    Msg("again");
    Msg("after");
    FlushLog();
    *nowhere = 1;
}

void clear_the_log()
{
    FlushLog();
    ClearLog();
    Msg("line only in memory"); // The same line as before.
    Msg("line in the file");
    FlushLog();
    *nowhere = 1;
}
const std::string signal_text = "! fatal POSIX signal ";

const std::map<std::string, void (*)()> scenarios = {
    {"locked-log", crash_while_another_thread_writes_the_log},
    {"stack-overflow", [] { overflow(0); }},
    {"stack-overflow-on-a-thread",
        [] {
            thread_spawn([](void*) { overflow(0); }, "overflow", 0, nullptr);
            wait_forever();
        }},
    {"assertion", fail_an_assertion},
    {"assertion-on-a-thread", fail_an_assertion_on_another_thread},
    {"damaged-memory", find_damaged_memory},
    {"ended-by-the-system", [] { raise(SIGTERM); }},
    {"parts", write_in_parts},
    {"cleared", clear_the_log},
    {"many-lines", write_more_than_the_memory_keeps},
};
} // namespace crash_log_tests

int CrashLogTests(int argument_count, char** arguments)
{
    using namespace crash_log_tests;

    if (argument_count == 3)
    {
        run_game(arguments[2], scenarios.at(arguments[1]));
        std::_Exit(0); // It should have crashed.
    }

#if defined(_WIN32)
    if (!std::getenv("COMSPEC")) // system() needs it, and Wine may not set it.
        _putenv_s("COMSPEC", "C:\\windows\\system32\\cmd.exe");
#endif
    const std::string fault = signal_text + std::to_string(SIGSEGV);
    Result result = crash("locked-log", "address 0x0000000000000000, main thread");
    check(result.has(fault), "locked-log: another signal");
    check(result.has("written while the lock is taken"), "locked-log: the line of the other thread is lost");
    check(result.stack_frames() >= 4, "locked-log: the stack is missing");
    check(result.at("line in the file") == result.log.rfind("line in the file") &&
            result.at("line only in memory") == result.log.rfind("line only in memory"),
        "locked-log: lines are written twice");

    // The stack is the one that is full.
    result = crash("stack-overflow", fault.c_str());
    check(result.stack_frames() >= 20, "stack-overflow: the stack is missing");
    result = crash("stack-overflow-on-a-thread", "another thread");
    check(result.stack_frames() >= 20, "stack-overflow-on-a-thread: the stack is missing");

    result = crash("assertion", "the reason");
    check(result.has(fault), "assertion: the crash save did not run");
    check(result.at("the reason") < result.at("the crash save runs"), "assertion: the save comes before the reason");
    result = crash("assertion-on-a-thread", "the reason");
    check(result.has(signal_text + std::to_string(SIGABRT)) && !result.has("the crash save runs"),
        "assertion-on-a-thread: a game was saved");
    result = crash("damaged-memory", "CorePanic");
    check(!result.has("the crash save runs"), "damaged-memory: a game was saved");

    crash("ended-by-the-system", (signal_text + std::to_string(SIGTERM)).c_str());
    result = crash("parts", fault.c_str());
    check(result.has("line only in memory\r\nFIRST\r\nagain [3]\r\nafter\r\n"), "parts: the file differs from the log");
    check(result.at("line in the file") == result.log.rfind("line in the file"), "parts: lines are written twice");
    result = crash("cleared", fault.c_str());
    check(result.log.starts_with("line only in memory\r\nline in the file\r\n"), "cleared: older lines are left");
    result = crash("many-lines", fault.c_str());
    check(result.has("some lines are missing here") && result.has("fill the memory: 4999\r\n"),
        "many-lines: the end or the note about the gap is missing");

    std::fputs(failures.c_str(), stderr);
    if (!failures.empty())
        return EXIT_FAILURE;
    std::puts("crash log: ok");
    return EXIT_SUCCESS;
}
