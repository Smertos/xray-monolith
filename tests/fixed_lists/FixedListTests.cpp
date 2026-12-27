// Lists with a fixed capacity must not write past their end, and the lines of
// the log must be readable while other threads write to it.
#include "stdafx.h"

#include "../../src/xrCDB/Frustum.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include "../../src/xrGame/Actor_Flags.h"

// The animation headers expect these from the engine.
#define ENGINE_API
#define ECORE_API
#include "../../src/xrEngine/SkeletonMotions.h"
#include "../../src/Include/xrRender/animation_blend.h"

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
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::cerr << "FAIL: " << message << std::endl;
    std::_Exit(EXIT_FAILURE);
}

using List = svector<int, 6>;

struct Guarded
{
    List list;
    int neighbour = 77;
};

int log_lines_with(LPCSTR text)
{
    int count = 0;
    xr_string line;
    for (u32 index = 0; LogLine(index, line); ++index)
        count += strstr(line.c_str(), text) != nullptr;
    return count;
}

void a_full_list_drops_elements()
{
    Guarded guarded;
    for (int value = 0; value != 9; ++value)
        guarded.list.push_back(value);
    require(guarded.list.size() == 6 && guarded.list.back() == 5, "push_back changed a full list");
    guarded.list.insert(0, guarded.neighbour);
    require(guarded.list.size() == 6 && guarded.list[0] == 0, "insert changed a full list");
    guarded.list.last() = 42;
    guarded.list.inc();
    require(guarded.list.size() == 6 && guarded.list.back() == 42, "last() left a full list");
    guarded.list.resize(100);
    require(guarded.list.size() == 6, "resize() went past the capacity");
    int source[20] = {};
    guarded.list.assign(source, 20);
    require(guarded.list.size() == 6, "assign() went past the capacity");
    require(!guarded.list.has_room(), "a full list claims to have room");
    require(guarded.neighbour == 77, "a full list overwrote its neighbour");

    guarded.list.erase(0u);
    require(guarded.list.has_room(), "a list with room claims to be full");
    guarded.list.push_back(9);
    require(guarded.list.size() == 6 && guarded.list.back() == 9, "a list with room lost an element");

    require(log_lines_with("fixed capacity") == 1, "the loss was not logged exactly once");
    require(log_lines_with("svector") == 1, "the log line does not name the list");
}

void clipping_a_full_polygon_stays_in_bounds()
{
    sPoly source;
    sPoly clipped;
    for (int index = 0; index != FRUSTUM_SAFE; ++index)
    {
        const float angle = PI_MUL_2 * index / FRUSTUM_SAFE;
        source.push_back(Fvector().set(_cos(angle), _sin(angle), 0.f));
    }
    Fmatrix identity;
    identity.identity();
    Fplane planes[4];
    planes[0].n.set(1.f, 0.f, 0.f);
    planes[1].n.set(-1.f, 0.f, 0.f);
    planes[2].n.set(0.f, 1.f, 0.f);
    planes[3].n.set(0.f, -1.f, 0.f);
    for (Fplane& plane : planes)
        plane.d = -2.f;
    CFrustum frustum;
    frustum.CreateFromPlanes(planes, 4);
    const sPoly* result = frustum.ClipPoly(source, clipped);
    require(result && result->size() >= FRUSTUM_SAFE - 1 && result->size() <= FRUSTUM_SAFE,
        "a full polygon inside the frustum was not kept");
}

void log_lines_are_copies()
{
    ClearLog();
    std::atomic_bool stop{false};
    std::thread writer([&stop] {
        for (int line = 0; !stop; ++line)
            Msg("a line of the log that is too long for a small string %d", line);
    });
    xr_string line;
    for (int round = 0; round != 3000; ++round)
    {
        for (u32 count = LogLineCount(), index = count > 40 ? count - 40 : 0; index < count; ++index)
            require(!LogLine(index, line) || strstr(line.c_str(), "a line of the log that") == line.c_str(),
                "a log line is damaged");
        if (round % 500 == 499)
            ClearLog();
    }
    stop = true;
    writer.join();
    ClearLog();
    require(LogLineCount() == 0 && !LogLine(0, line), "the log was not cleared");
}

// A full list of animations gives up a fading one before one that still plays.
void the_weakest_fading_animation_goes_first()
{
    CBlend blends[4] = {};
    svector<CBlend*, 4> list;
    const float amounts[] = {0.5f, 0.1f, 0.4f, 0.3f};
    for (int index = 0; index != 4; ++index)
    {
        blends[index].blendAmount = amounts[index];
        blends[index].set_accrue_state();
        list.push_back(&blends[index]);
    }
    require(weakest_blend(list) == 1, "the weakest animation was not chosen");
    blends[0].set_falloff_state();
    require(weakest_blend(list) == 0, "an animation that still plays was chosen before a fading one");
    blends[2].set_falloff_state();
    require(weakest_blend(list) == 2, "the weakest fading animation was not chosen");
}

// The text of a shared string may be longer than a page.
void long_strings_are_shared()
{
    const std::string text(20000, 'a');
    const shared_str first(text.c_str());
    const shared_str second(text.c_str());
    require(first.size() == text.size() && text == first.c_str(), "a long string was cut");
    require(first.c_str() == second.c_str(), "a long string was stored twice");
}

// Prints the cost of the check in the tightest loop there is.
void report_cost()
{
    using clock = std::chrono::steady_clock;
    svector<int, 128> list;
    u64 sum = 0;
    constexpr int Rounds = 4000000;
    const clock::time_point start = clock::now();
    for (int round = 0; round != Rounds; ++round)
    {
        list.clear();
        for (int value = 0; value != 100; ++value)
            list.push_back(value ^ round);
        sum += list[round % 100];
    }
    const std::chrono::duration<double, std::nano> elapsed = clock::now() - start;
    std::cout << "push_back: " << elapsed.count() / Rounds / 100 << " ns (" << sum % 7 << ")" << std::endl;
}
} // namespace

int main()
{
    Core._initialize("FixedListTests", nullptr, FALSE);
    a_full_list_drops_elements();
    clipping_a_full_polygon_stays_in_bounds();
    log_lines_are_copies();
    the_weakest_fading_animation_goes_first();
    long_strings_are_shared();
    report_cost();
    std::cout << "fixed list tests passed" << std::endl;
    // Engine teardown is not part of this test.
    std::_Exit(EXIT_SUCCESS);
}
