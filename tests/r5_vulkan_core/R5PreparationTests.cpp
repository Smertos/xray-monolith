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
    require(!preparation.take_finished(), "a product appeared before it was made");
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
    std::optional<std::pair<std::string, std::unique_ptr<std::string>>> second;
    while (!second)
        second = preparation.take_finished();
    require(second->first == "second" && *second->second == "made second", "a wrong product");
    require(!preparation.take_finished() && workshop.made == 3, "something was made without need");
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
        require(!preparation.take_finished(), "clear kept a product");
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
        int taken = 0;
        for (int name = 499; name >= 0; --name)
            taken += preparation.take(std::to_string(name)) != nullptr;
        for (std::thread& thread : threads)
            thread.join();
        while (taken < made)
            taken += preparation.take_finished().has_value();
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
    // Fill waiting_ to the cap of 2; "d" is deterministically dropped without being marked known.
    preparation.request("b");
    preparation.request("c");
    preparation.request("d");
    workshop.open = true;
    require(preparation.take("a") != nullptr, "in-flight item missing");
    std::vector<std::string> done;
    while (done.size() < 2)
    {
        if (auto item = preparation.take_finished())
            done.push_back(item->first);
        else
            std::this_thread::yield();
    }
    require(workshop.made == 3, "overflow request was not bounded");
    // Now space is free, so requesting "d" again succeeds.
    preparation.request("d");
    workshop.wait_for(workshop.made, 4);
    require(preparation.take("d") != nullptr, "dropped request could not be made later");
}
} // namespace r5_preparation_tests

int R5PreparationTests(int, char**)
{
    r5_preparation_tests::each_name_is_made_once();
    r5_preparation_tests::clear_allows_new_requests();
    r5_preparation_tests::many_threads_may_ask();
    r5_preparation_tests::pending_limit_drops_overflow_without_forgetting_later();
    return 0;
}
