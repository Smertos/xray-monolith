// Several threads draw random numbers at the same time. The nightly run repeats this
// test with ThreadSanitizer.
#include "stdafx.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <thread>

namespace
{
std::atomic<int> running = 0;
std::array<s32, 4> first_numbers;

void draw(void* result)
{
    *static_cast<s32*>(result) = ::Random.randI() << 15 | ::Random.randI();
    Fvector direction;
    for (int index = 0; index != 200000; ++index)
        direction.random_dir();
    --running;
}
} // namespace

int RandomTests(int, char**)
{
    CRandom expected(1234);
    ::Random.seed(1234);
    running = static_cast<int>(first_numbers.size());
    for (s32& number : first_numbers)
        thread_spawn(draw, "random test", 0, &number);

    bool own_sequence = true;
    while (running != 0)
        own_sequence = own_sequence && ::Random.randI() == expected.randI();
    if (!own_sequence)
        std::fputs("FAIL: another thread changed the random numbers of this one\n", stderr);

    const bool differ = std::set<s32>(first_numbers.begin(), first_numbers.end()).size() > 1;
    if (!differ)
        std::fputs("FAIL: all threads start with the same random numbers\n", stderr);
    return own_sequence && differ ? EXIT_SUCCESS : EXIT_FAILURE;
}
