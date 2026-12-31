#include "R5Preparation.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace r5_preparation_tests
{
using Preparation = xray::render::r5::R5Preparation<std::unique_ptr<std::string>>;
using ByteCache = xray::render::r5::R5ByteCache;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(EXIT_FAILURE);
}

// Lets the test decide when the thread may go on.
struct Workshop
{
    std::unique_ptr<std::string> make(const std::string& name)
    {
        ++begun;
        while (!open)
            std::this_thread::yield();
        ++made;
        return name == "broken" ? nullptr : std::make_unique<std::string>("made " + name);
    }

    void wait_for(const std::atomic<int>& counter, int value) const
    {
        while (counter < value)
            std::this_thread::yield();
    }

    std::atomic<bool> open = false;
    std::atomic<int> begun = 0;
    std::atomic<int> made = 0;
};

void each_name_is_made_once()
{
    Workshop workshop;
    Preparation preparation("test", [&](const std::string& name) { return workshop.make(name); });
    preparation.request("first");
    workshop.wait_for(workshop.begun, 1);
    preparation.request("first");
    preparation.request("broken");
    preparation.request("second");
    preparation.request("third");
    require(!preparation.contains_finished("first"), "a product appeared before it was made");
    require(!preparation.take("third"), "a name that was not begun is not left to the caller");
    preparation.request("third");
    require(!preparation.take("fourth"), "a product appeared without a request");
    preparation.request("fourth");
    std::thread opener([&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            workshop.open = true;
        });
    const auto first = preparation.take("first");
    opener.join();
    require(first && *first == "made first", "take did not wait for a product in the making");
    require(!preparation.take("first"), "a product was handed out twice");
    while (!preparation.contains_finished("second"))
        std::this_thread::yield();
    const auto second = preparation.take("second");
    require(second && *second == "made second", "a wrong product");
    require(!preparation.contains_finished("broken") && workshop.made == 3,
        "something was made without need");
}

void clear_allows_new_requests()
{
    Workshop workshop;
    workshop.open = true;
    Preparation preparation("test", [&](const std::string& name) { return workshop.make(name); });
    for (int round = 1; round <= 100; ++round)
    {
        preparation.request("name");
        workshop.wait_for(workshop.made, round);
        preparation.clear();
        require(!preparation.contains_finished("name"), "clear kept a product");
    }
}

void many_threads_may_ask()
{
    std::atomic<int> made = 0;
    {
        Preparation preparation("test", [&](const std::string& name)
            {
                ++made;
                return std::make_unique<std::string>(name);
            });
        std::vector<std::thread> threads;
        for (int thread = 0; thread != 4; ++thread)
        {
            threads.emplace_back([&]
                {
                    for (int name = 0; name != 500; ++name)
                        preparation.request(std::to_string(name));
                });
        }
        for (int name = 499; name >= 0; --name)
            (void)preparation.take(std::to_string(name));
        for (std::thread& thread : threads)
            thread.join();
        require(made <= 500, "a name was made twice");
        preparation.request("late");
    }
    require(made <= 501, "a stopped thread went on");
}

void pending_limit_drops_overflow_without_forgetting_later()
{
    Workshop workshop;
    Preparation preparation("test", [&](const std::string& name) { return workshop.make(name); }, 2);
    // "a" enters in_work_ and blocks on workshop.open.
    preparation.request("a");
    workshop.wait_for(workshop.begun, 1);
    // Fill waiting_ to the cap of 2; "d" is dropped without being marked known.
    preparation.request("b");
    preparation.request("c");
    preparation.request("d");
    workshop.open = true;
    require(preparation.take("a") != nullptr, "in-flight item missing");
    while (!preparation.contains_finished("b") || !preparation.contains_finished("c"))
        std::this_thread::yield();
    require(workshop.made == 3, "overflow request was not bounded");
    require(preparation.take("b") != nullptr && preparation.take("c") != nullptr,
        "queued items were lost");
    // Now space is free, so requesting "d" again succeeds.
    preparation.request("d");
    workshop.wait_for(workshop.made, 4);
    require(preparation.take("d") != nullptr, "dropped request could not be made later");
}

void byte_limit_evicts_oldest_and_forgets_it()
{
    Workshop workshop;
    workshop.open = true;
    Preparation preparation(
        "test",
        [&](const std::string& name) { return workshop.make(name); },
        8, 20,
        [](const std::unique_ptr<std::string>&) -> std::size_t { return 10; });

    preparation.request("a");
    workshop.wait_for(workshop.made, 1);
    while (!preparation.contains_finished("a"))
        std::this_thread::yield();
    preparation.request("b");
    workshop.wait_for(workshop.made, 2);
    while (!preparation.contains_finished("b"))
        std::this_thread::yield();
    require(preparation.finished_bytes() == 20, "byte accounting wrong before eviction");

    // Adding "c" exceeds 20 bytes and evicts "a".
    preparation.request("c");
    workshop.wait_for(workshop.made, 3);
    while (!preparation.contains_finished("c"))
        std::this_thread::yield();
    require(!preparation.contains_finished("a"), "oldest entry was not evicted");
    require(preparation.contains_finished("b") && preparation.contains_finished("c"),
        "newer entries were lost");
    require(preparation.finished_bytes() == 20, "byte limit exceeded");

    // Evicted "a" was forgotten, so requesting it again succeeds.
    preparation.request("a");
    workshop.wait_for(workshop.made, 4);
    while (!preparation.contains_finished("a"))
        std::this_thread::yield();
    require(preparation.take("a") != nullptr, "evicted entry could not be requested again");
    require(preparation.finished_bytes() == 10, "take did not release byte accounting");
}

void mark_loaded_skips_future_requests_and_clear_prepared_keeps_loaded()
{
    Workshop workshop;
    workshop.open = true;
    Preparation preparation(
        "test",
        [&](const std::string& name) { return workshop.make(name); },
        8, 100,
        [](const std::unique_ptr<std::string>&) -> std::size_t { return 10; });

    preparation.mark_loaded("already");
    preparation.request("already");
    preparation.request("fresh");
    workshop.wait_for(workshop.made, 1);
    while (!preparation.contains_finished("fresh"))
        std::this_thread::yield();
    require(workshop.made == 1, "loaded model was requested again");

    // clear_prepared drops "fresh" but still remembers "already".
    preparation.clear_prepared();
    require(!preparation.contains_finished("fresh") && preparation.finished_bytes() == 0,
        "clear_prepared kept finished items");
    preparation.request("already");
    preparation.request("fresh");
    workshop.wait_for(workshop.made, 2);
    while (!preparation.contains_finished("fresh"))
        std::this_thread::yield();
    require(workshop.made == 2, "clear_prepared forgot loaded names");

    // clear forgets loaded names too.
    preparation.clear();
    preparation.request("already");
    workshop.wait_for(workshop.made, 3);
    while (!preparation.contains_finished("already"))
        std::this_thread::yield();
    require(preparation.take("already") != nullptr, "clear did not forget loaded names");
}

void byte_cache_bounds_memory_and_deduplicates()
{
    ByteCache cache(4, 10);
    cache.store("m1", {1, 2, 3, 4, 5, 6});
    require(cache.has_or_loaded("m1") && cache.total_bytes() == 6, "first entry not stored");
    // Duplicate store is ignored.
    cache.store("m1", {9, 9, 9});
    require(cache.total_bytes() == 6, "duplicate store changed total bytes");
    // Oversized entry is ignored without evicting existing entries.
    cache.store("huge", std::vector<std::uint8_t>(11, 7));
    require(!cache.has_or_loaded("huge") && cache.contains_cached("m1"), "oversized store evicted cache");
    // Storing m2 evicts m1 to fit within 10 bytes.
    cache.store("m2", {1, 2, 3, 4, 5});
    require(!cache.contains_cached("m1") && cache.contains_cached("m2") && cache.total_bytes() == 5,
        "FIFO eviction failed");
    // take returns bytes, frees slot, and marks loaded so re-storing is ignored.
    const auto taken = cache.take("m2");
    require(taken.size() == 5 && cache.total_bytes() == 0 && cache.has_or_loaded("m2"),
        "take did not mark loaded");
    cache.store("m2", {1, 2});
    require(!cache.contains_cached("m2") && cache.total_bytes() == 0, "loaded motion was re-cached");
    // clear_cached keeps loaded, clear_all forgets loaded.
    cache.store("m3", {1, 2, 3});
    cache.clear_cached();
    require(!cache.contains_cached("m3") && cache.has_or_loaded("m2"), "clear_cached lost loaded state");
    cache.clear_all();
    require(!cache.has_or_loaded("m2"), "clear_all kept loaded state");
}
} // namespace r5_preparation_tests

int R5PreparationTests(int, char**)
{
    r5_preparation_tests::each_name_is_made_once();
    r5_preparation_tests::clear_allows_new_requests();
    r5_preparation_tests::many_threads_may_ask();
    r5_preparation_tests::pending_limit_drops_overflow_without_forgetting_later();
    r5_preparation_tests::byte_limit_evicts_oldest_and_forgets_it();
    r5_preparation_tests::mark_loaded_skips_future_requests_and_clear_prepared_keeps_loaded();
    r5_preparation_tests::byte_cache_bounds_memory_and_deduplicates();
    return 0;
}
