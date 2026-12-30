// The second thread collects the garbage of the scripts in small parts.
#include "pch_script.h"

#include "lua_collector.h"

#include <cstdio>
#include <cstdlib>

namespace lua_collector_tests
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(nullptr);
    std::_Exit(EXIT_FAILURE);
}

int counted;

lua_State* open_lua(const char* code)
{
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "count", [](lua_State*) { ++counted; return 0; });
    if (luaL_dostring(L, code))
    {
        std::fprintf(stderr, "%s\n", lua_tostring(L, -1));
        require(false, "the script does not run");
    }
    return L;
}

int number(lua_State* L, const char* name)
{
    lua_getglobal(L, name);
    const int value = static_cast<int>(lua_tointeger(L, -1));
    lua_pop(L, 1);
    return value;
}

void call(lua_State* L, const char* name)
{
    lua_getglobal(L, name);
    if (lua_pcall(L, 0, 0, 0))
    {
        std::fprintf(stderr, "%s\n", lua_tostring(L, -1));
        require(false, "a function of the script fails");
    }
}

// Ten hours with 40 frames in a second. A cycle takes 1 ms for each MB. What it frees is
// what was garbage when it began.
void test_long_play(int live, int garbage_per_frame, bool keeps_up)
{
    CLuaCollector collector;
    collector.cycle_ended(live);
    int size = live, at_start = 0, peak = 0, early_peak = 0, rests = 0;
    long long left = 0;
    bool behind = false;
    constexpr int Frames = 10 * 3600 * 40;
    for (int frame = 0; frame != Frames; ++frame)
    {
        size += garbage_per_frame;
        peak = std::max(peak, size);
        if (frame == Frames / 100)
            early_peak = peak;
        const long long time = collector.begin_frame(size).count();
        if (time == 0)
        {
            ++rests;
            continue;
        }
        if (left <= 0)
        {
            left = size;
            at_start = size;
        }
        left -= time;
        if (left <= 0)
        {
            size -= at_start - live;
            collector.cycle_ended(size);
        }
        behind |= collector.behind(size);
    }
    require(behind != keeps_up, "the scripts pay at the wrong time");
    if (!keeps_up)
        return;
    std::printf("%d MB alive, %d KB per frame: at most %d MB in 6 minutes, %d MB in 10 hours\n", live / 1024, garbage_per_frame, early_peak / 1024, peak / 1024);
    require(peak < early_peak + early_peak / 50, "the memory of the scripts grows in long play");
    require(peak < live * 3, "the scripts need too much memory");
    require(rests > Frames / 10, "the collector never rests");
}

// The script engine of the game with a real heap
void test_frames(bool drawing_ends_early)
{
    lua_State* L = open_lua(
        "keep = {} made = 0 finalized = 0\n"
        "local function object()\n"
        "  local o = newproxy(true) made = made + 1\n"
        "  getmetatable(o).__gc = function() finalized = finalized + 1 end\n"
        "  return o\n"
        "end\n"
        "for i = 1, 20000 do keep[i] = { id = i, name = 'object' .. i } end\n"
        "local n = 0\n"
        "function frame()\n"
        "  for i = 1, 200 do n = n + 1 keep[n % 20000 + 1] = { id = n, name = 'object' .. n } end\n"
        "  for i = 1, 20 do keep[(n + i * 7) % 20000 + 1].object = object() end\n"
        "end\n"
        "function check() for i = 1, 20000 do local t = keep[i] assert(t.name == 'object' .. t.id) end end\n");
    lua_gc(L, LUA_GCCOLLECT, 0);
    const int live = lua_gc(L, LUA_GCCOUNT, 0);

    CLuaCollector collector;
    collector.cycle_ended(live);
    const std::atomic_bool drawing = !drawing_ends_early;
    int peak = 0, rests = 0;
    for (int frame = 0; frame != 5000; ++frame)
    {
        call(L, "frame");
        rests += collector.collect(L, drawing, 1875) == 0;
        peak = std::max(peak, lua_gc(L, LUA_GCCOUNT, 0));
    }
    call(L, "check");
    require(rests > 100, "the collector of a real heap never rests");
    std::printf("a real heap of %d MB needs at most %d MB, %d frames of rest\n", live / 1024, peak / 1024, rests);
    require(peak < live * 4 + 32 * 1024, "a real heap grows");
    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCCOLLECT, 0);
    require(number(L, "made") == 100000, "the script did not make all its objects");
    require(number(L, "finalized") > 80000, "finalizers did not run");
    lua_close(L);
}

// What scripts can see of a cycle. It is the same in small steps and all at once.
void test_order(bool small_steps)
{
    lua_State* L = open_lua(
        "jit.off()\n"
        "order = {} errors = 0 weak_checks = 0 wrong = 0\n"
        "local function object(finalizer) local o = newproxy(true) getmetatable(o).__gc = finalizer return o end\n"
        "values = setmetatable({}, { __mode = 'v' }) keys = setmetatable({}, { __mode = 'k' })\n"
        "alive = object(function() wrong = wrong + 1 end) values.alive = alive keys[alive] = 1\n"
        "function make(kind)\n"
        "  order = {}\n"
        "  for i = 1, 1000 do\n"
        "    if kind == 'plain' then\n"
        "      values[i] = object(function() order[#order + 1] = i end)\n"
        "    elseif kind == 'key' then\n" // It leads to its value until its finalizer has run.
        "      keys[object(function(o) order[#order + 1] = i if keys[o] ~= i then wrong = wrong + 1 end end)] = i\n"
        "    elseif kind == 'reached' then\n" // Only the finalizer still holds the table.
        "      local t = {} values[i] = t\n"
        "      object(function() order[#order + 1] = i if values[i] ~= t then wrong = wrong + 1 end end)\n"
        "    elseif kind == 'own' then\n" // The weak table belongs to the finalizer.
        "      local own = setmetatable({ {}, alive }, { __mode = 'v' })\n"
        "      object(function() order[#order + 1] = i if own[1] or own[2] ~= alive then wrong = wrong + 1 end end)\n"
        "    end\n"
        "  end\n"
        "end\n"
        "function check()\n"
        "  assert(#order == 1000, 'finalizers: ' .. #order)\n"
        "  for i = 1, 1000 do assert(order[i] == 1001 - i, 'the newest object is not the first') end\n"
        "  assert(wrong == 0, 'wrong: ' .. wrong)\n"
        "  assert(values.alive == alive and keys[alive] == 1, 'a weak table lost a live object')\n"
        "end\n"
        "function make_plain() make('plain') end function make_key() make('key') end\n"
        "function make_reached() make('reached') end function make_own() make('own') end\n"
        "function touch() for i = 1, 10 do keep = { keep and keep[1], tostring(i) } end end\n");
    for (const char* make : {"make_plain", "make_key", "make_reached", "make_own"})
    {
        // All objects die in the same cycle.
        lua_gc(L, LUA_GCCOLLECT, 0);
        lua_gc(L, LUA_GCSTOP, 0);
        call(L, make);
        if (small_steps)
        {
            int steps = 0;
            while (lua_gc(L, LUA_GCSTEP, 0) != 1)
            {
                lua_gc(L, LUA_GCSTOP, 0); // Only this loop takes steps.
                call(L, "touch");
                ++steps;
            }
            require(steps > 5, "the cycle was not divided");
        }
        else
            lua_gc(L, LUA_GCCOLLECT, 0);
        call(L, "check");
    }
    lua_close(L);
}

// The state is closed after every possible number of steps of a cycle.
void test_close()
{
    for (int steps = 0;; ++steps)
    {
        counted = 0;
        lua_State* L = open_lua(
            "collectgarbage() collectgarbage('stop')\n"
            "local t = {} for i = 1, 3000 do\n"
            "  local o = newproxy(true) getmetatable(o).__gc = function() count() end\n"
            "  if i % 2 == 0 then t[i] = o end\n"
            "end keep = t");
        bool ended = false;
        for (int step = 0; step != steps && !ended; ++step)
            ended = lua_gc(L, LUA_GCSTEP, 0) == 1;
        lua_close(L);
        require(counted == 3000, "closing in the middle of a cycle loses a finalizer");
        if (ended)
            return;
    }
}
} // namespace lua_collector_tests

int LuaCollectorTests(int, char**)
{
    using namespace lua_collector_tests;

    test_long_play(50 * 1024, 90, true);
    test_long_play(50 * 1024, 400, true);
    test_long_play(8 * 1024, 90, true);
    test_long_play(50 * 1024, 20000, false);
    test_frames(false);
    test_frames(true);
    test_order(false);
    test_order(true);
    test_close();
    std::puts("PASS");
    return 0;
}
