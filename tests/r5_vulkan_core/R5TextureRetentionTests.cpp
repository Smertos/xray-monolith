#include "R5TextureRetention.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace r5_texture_retention_tests
{
using namespace xray::render::r5;
using Clock = R5TextureRetention::Clock;

void require(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void textures_of_the_last_level_go_once_the_new_one_had_time()
{
    constexpr auto wait = R5TextureRetention::Delay;
    constexpr std::chrono::seconds second{1};
    R5TextureRetention retention;
    Clock::time_point now{std::chrono::hours(1)};
    require(!retention.scan_due(now), "a scan ran without a level");
    retention.level_loaded(now);
    const std::uint64_t first = retention.level();
    require(retention.scan_due(now + wait) && !retention.scan_due(now + 10 * wait),
        "the scan did not run exactly once");

    // While the next level loads, nothing goes.
    retention.level_unloaded();
    now += 10 * wait;
    require(!retention.scan_due(now), "a scan ran between two levels");
    retention.level_loaded(now);
    require(!retention.scan_due(now + wait - second) && retention.scan_due(now + wait),
        "the scan did not wait for the objects of the level");
    require(retention.expired(false, first, false), "a texture of the last level stayed");
    require(!retention.expired(true, first, false), "a texture in use expired");
    // An effect has a user only while a frame is drawn, and may pause for minutes.
    require(!retention.expired(false, retention.level(), false),
        "a texture of the current level expired");

    // A level that the player leaves at once has no scan.
    retention.level_unloaded();
    require(!retention.scan_due(now + 10 * wait), "the scan of a level outlived it");
}

void short_memory_takes_everything_without_a_user()
{
    const R5TextureRetention retention;
    require(retention.expired(false, retention.level(), true),
        "an unused texture stayed in short memory");
    require(!retention.expired(true, retention.level(), true),
        "short memory took a texture in use");
}

void removal_reports_where_the_entries_went()
{
    std::vector<std::string> entries = {"a", "b", "c", "d", "e"};
    const std::vector<std::string> original = entries;
    std::vector<std::size_t> new_index;
    r5_remove_entries(entries, new_index,
        [](const std::string& entry) { return entry == "a" || entry == "d"; });
    require(entries == std::vector<std::string>{"b", "c", "e"}, "the wrong entries were removed");
    for (const std::size_t kept : {1U, 2U, 4U})
        require(entries[new_index[kept]] == original[kept], "an index lost its entry");
    r5_remove_entries(entries, new_index, [](const std::string&) { return false; });
    require(new_index == std::vector<std::size_t>{0, 1, 2}, "indices moved without a removal");
}
} // namespace r5_texture_retention_tests

int R5TextureRetentionTests(int, char**)
{
    using namespace r5_texture_retention_tests;
    textures_of_the_last_level_go_once_the_new_one_had_time();
    short_memory_takes_everything_without_a_user();
    removal_reports_where_the_entries_went();
    return EXIT_SUCCESS;
}
