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

void unused_textures_go_only_after_the_next_level_had_time_to_take_them()
{
    constexpr auto wait = R5TextureRetention::Delay;
    constexpr std::chrono::seconds second{1};
    R5TextureRetention retention;
    R5TextureRetention::Use left;
    R5TextureRetention::Use shared;
    Clock::time_point now{std::chrono::hours(1)};
    retention.level_loaded(now);
    require(!retention.expired(left, true, false, now), "a used texture expired");

    // Without a level, and while the next one loads, nothing goes.
    retention.level_unloaded();
    now += 10 * wait;
    require(!retention.expired(left, false, false, now) &&
            !retention.expired(shared, false, false, now), "a texture expired between two levels");

    retention.level_loaded(now);
    require(!retention.expired(left, false, false, now) &&
            !retention.expired(shared, false, false, now), "a texture expired with the level load");
    // An object of the new level appears and takes one of them back.
    now += wait - second;
    require(!retention.expired(left, false, false, now) &&
            !retention.expired(shared, true, false, now), "a texture expired too early");
    now += second;
    require(retention.expired(left, false, false, now), "an unused texture stayed");
    require(!retention.expired(shared, true, false, now), "a shared texture expired");
    // Its time starts again when it loses its user.
    now += wait;
    require(!retention.expired(shared, false, false, now), "the time of an earlier use counted");
    now += wait;
    require(retention.expired(shared, false, false, now), "a texture without a user stayed");
}

void short_memory_does_not_wait()
{
    R5TextureRetention retention;
    R5TextureRetention::Use use;
    const Clock::time_point now{std::chrono::hours(1)};
    require(retention.expired(use, false, true, now), "an unused texture stayed in short memory");
    require(!retention.expired(use, true, true, now), "short memory took a texture in use");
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
    unused_textures_go_only_after_the_next_level_had_time_to_take_them();
    short_memory_does_not_wait();
    removal_reports_where_the_entries_went();
    return EXIT_SUCCESS;
}
