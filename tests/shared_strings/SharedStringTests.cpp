// Several threads of the engine copy the same shared strings and write to the log,
// while the main thread frees the strings that nobody uses.
// SharedStringTests benchmark   measures the costs instead
#include "stdafx.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace shared_string_tests
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

u32 references(const shared_str& text) { return text._get()->dwReference; }

void threads_share_strings()
{
    constexpr int threads = 4;
    constexpr int rounds = 50000;
    const shared_str common = "wpn_ak74";
    const u32 before = references(common);
    std::atomic<int> running = threads;
    std::vector<std::thread> users;
    for (int index = 0; index != threads; ++index)
    {
        users.emplace_back([&, index] {
            std::vector<shared_str> kept(16);
            string64 name;
            for (int round = 0; round != rounds; ++round)
            {
                kept[round % kept.size()] = common;
                // Both threads of a pair use this name, and nobody keeps it for long.
                xr_sprintf(name, "transient_%d", (round + index % 2) % 64);
                const shared_str transient = name;
                const shared_str copy = transient;
                require(!xr_strcmp(copy, name), "a string was freed while it was in use");
                if (round % 1000 == 0)
                    Msg("thread %d, round %d", index, round);
            }
            --running;
        });
    }
    while (running != 0)
    {
        g_pStringContainer->clean();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    for (std::thread& user : users)
        user.join();
    require(references(common) == before, "the number of references is wrong");
}

void equal_log_lines_are_counted()
{
    ClearLog();
    Msg("first");
    for (int index = 0; index != 3; ++index)
        Msg("the same");
    Msg("last");
    xr_string line;
    require(LogLineCount() == 3 && LogLine(1, line) && line == "the same [3]", "equal log lines were not joined");
    ClearLog();
}

template <typename Function>
void measure(const char* what, int threads, Function function)
{
    constexpr int rounds = 2000000;
    double best = 1e9;
    for (int run = 0; run != 5; ++run)
    {
        std::vector<std::thread> workers;
        const auto start = std::chrono::steady_clock::now();
        for (int index = 0; index != threads; ++index)
            workers.emplace_back([&] {
                for (int round = 0; round != rounds; ++round)
                    function(round);
            });
        for (std::thread& worker : workers)
            worker.join();
        const std::chrono::duration<double, std::nano> time = std::chrono::steady_clock::now() - start;
        best = std::min(best, time.count() / rounds);
    }
    std::printf("%-44s %6.1f ns\n", what, best);
}

void benchmark()
{
    static std::vector<shared_str> names;
    for (int index = 0; index != 1024; ++index)
        names.push_back(("section_" + std::to_string(index)).c_str());
    const auto copy = [](int round) { const shared_str text = names[round & 1023]; (void)text; };
    measure("copy and drop a string, 1 thread", 1, copy);
    measure("copy and drop a string, 2 threads", 2, copy);
    measure("copy and drop one string, 2 threads", 2, [](int) { const shared_str text = names[0]; (void)text; });
    measure("look a string up by its text", 1, [](int round) { const shared_str text = *names[round & 1023]; (void)text; });
    measure("copy a list of 1024 strings, per string", 1, [](int round) {
        if ((round & 1023) == 0)
            const std::vector<shared_str> list = names;
    });
}
} // namespace shared_string_tests

int SharedStringTests(int argument_count, char** arguments)
{
    using namespace shared_string_tests;

    Core._initialize("shared_strings", nullptr, FALSE);
    if (argument_count > 1 && !std::strcmp(arguments[1], "benchmark"))
    {
        benchmark();
        return EXIT_SUCCESS;
    }
    threads_share_strings();
    equal_log_lines_are_counted();
    std::puts("shared strings: ok");
    std::fflush(stdout);
    // Engine teardown is not part of this test.
    std::_Exit(EXIT_SUCCESS);
}
