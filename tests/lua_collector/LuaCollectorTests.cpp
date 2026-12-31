// The second thread collects the garbage of the scripts in small parts.
//
// The objects come from a function in C. newproxy() keeps a weak table of its own, and
// then the collector works in another order than with the objects of the game.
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

// object(finalizer) returns a userdata with its own metatable.
int make_object(lua_State* L)
{
    lua_newuserdata(L, 8);
    lua_newtable(L);
    if (lua_isfunction(L, 1))
    {
        lua_pushvalue(L, 1);
        lua_setfield(L, -2, "__gc");
    }
    lua_setmetatable(L, -2);
    return 1;
}

lua_State* open_lua(const char* code)
{
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "count", [](lua_State*) { ++counted; return 0; });
    lua_register(L, "object", &make_object);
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
    using Collector = CLuaCollector;
    int size = live, at_start = 0, peak = 0, early_peak = 0, rests = 0;
    long long left = 0;
    bool collecting = false, behind = false;
    constexpr int Frames = 10 * 3600 * 40;
    for (int frame = 0; frame != Frames; ++frame)
    {
        size += garbage_per_frame;
        peak = std::max(peak, size);
        if (frame == Frames / 100)
            early_peak = peak;
        if (!collecting)
        {
            if (Collector::rests(size, live))
            {
                ++rests;
                continue;
            }
            collecting = true;
            left = at_start = size;
        }
        behind |= Collector::behind(size, live);
        left -= Collector::time(size, live).count();
        if (left <= 0)
        {
            size -= at_start - live;
            collecting = false;
        }
    }
    std::printf("%d MB alive, %d KB per frame: at most %d MB in 6 minutes, %d MB in 10 hours\n", live / 1024, garbage_per_frame, early_peak / 1024, peak / 1024);
    require(peak < early_peak + early_peak / 50, "the memory of the scripts grows in long play");
    require(behind != keeps_up, "the scripts pay at the wrong time");
    if (keeps_up)
        require(peak < live * 2, "the scripts need too much memory");
    if (garbage_per_frame < 500)
        require(rests > Frames / 50, "the collector never rests");
}

// The script engine of the game with a real heap
void test_frames(bool drawing_ends_early)
{
    lua_State* L = open_lua(
        "keep = {} made = 0 finalized = 0\n"
        "local function counted() made = made + 1 return object(function() finalized = finalized + 1 end) end\n"
        "for i = 1, 20000 do keep[i] = { id = i, name = 'object' .. i } end\n"
        "local n = 0\n"
        "function frame()\n"
        "  for i = 1, 200 do n = n + 1 keep[n % 20000 + 1] = { id = n, name = 'object' .. n } end\n"
        "  for i = 1, 20 do keep[(n + i * 7) % 20000 + 1].object = counted() end\n"
        "end\n"
        "function check() for i = 1, 20000 do local t = keep[i] assert(t.name == 'object' .. t.id) end end\n");
    lua_gc(L, LUA_GCCOLLECT, 0);
    const int live = lua_gc(L, LUA_GCCOUNT, 0);

    CLuaCollector collector;
    const std::atomic_bool drawing = !drawing_ends_early;
    int peak = 0, rests = 0;
    for (int frame = 0; frame != 5000; ++frame)
    {
        call(L, "frame");
        rests += collector.collect(L, drawing, 1875) == 0;
        peak = std::max(peak, lua_gc(L, LUA_GCCOUNT, 0));
    }
    call(L, "check");
    // Without time to draw, a frame without steps can also mean that the undivided part waits.
    require(drawing_ends_early || rests > 100, "the collector of a real heap never rests");
    std::printf("a real heap of %d MB needs at most %d MB, %d frames without steps\n", live / 1024, peak / 1024, rests);
    require(peak < live * 4 + 32 * 1024, "a real heap grows");
    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCCOLLECT, 0);
    require(number(L, "made") == 100000, "the script did not make all its objects");
    require(number(L, "finalized") > 80000, "finalizers did not run");
    lua_close(L);
}

// A long frame makes much garbage, and the second thread gets few steps for it. The memory
// must not grow with each cycle.
void test_long_frames(int steps_per_frame, int objects_per_frame)
{
    const int frames = 240000 / objects_per_frame; // About 60 MB of garbage
    lua_State* L = open_lua(
        "jit.off() keep = {} for i = 1, 40000 do keep[i] = { id = i, name = 'object' .. i } end\n"
        "local n = 0\n"
        "function garbage(count)\n"
        "  for i = 1, count do n = n + 1 keep[n % 40000 + 1] = { id = n, name = 'object' .. n } object(function() end) end\n"
        "end\n");
    lua_gc(L, LUA_GCCOLLECT, 0);
    const int live = lua_gc(L, LUA_GCCOUNT, 0);
    CLuaCollector collector;
    const std::atomic_bool drawing = true;
    int early_peak = 0, peak = 0;
    for (int frame = 0; frame != frames; ++frame)
    {
        lua_getglobal(L, "garbage");
        lua_pushinteger(L, objects_per_frame);
        require(lua_pcall(L, 1, 0, 0) == 0, "the script fails");
        collector.collect(L, drawing, steps_per_frame);
        int& highest = frame < frames / 2 ? early_peak : peak;
        highest = std::max(highest, lua_gc(L, LUA_GCCOUNT, 0));
    }
    std::printf("%d steps for %d objects per frame, %d MB alive: at most %d MB, later %d MB\n", steps_per_frame, objects_per_frame, live / 1024, early_peak / 1024, peak / 1024);
    // How far a cycle gets in a frame depends on the machine, so the peaks differ a little.
    require(peak < early_peak * 3 / 2 + 4 * 1024, "the memory grows with each cycle");
    require(peak < live * 4 + 24 * 1024, "too much garbage in long frames");
    lua_close(L);
}

// What scripts can see of a cycle. It is the same in small steps and all at once.
void test_order(bool small_steps)
{
    lua_State* L = open_lua(
        "jit.off()\n"
        "order = {} errors = 0 weak_checks = 0 wrong = 0\n"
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
            while (lua_gc(L, LUA_GCONESTEP, 0) != 1)
            {
                lua_gc(L, LUA_GCSTOP, 0); // Only this loop takes steps.
                call(L, "touch");
                ++steps;
            }
            require(steps > 2, "the cycle was not divided");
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
            "  local o = object(function() count() end)\n"
            "  if i % 2 == 0 then t[i] = o end\n"
            "end keep = t");
        bool ended = false;
        for (int step = 0; step != steps && !ended; ++step)
            ended = lua_gc(L, LUA_GCONESTEP, 0) == 1;
        lua_close(L);
        require(counted == 3000, "closing in the middle of a cycle loses a finalizer");
        if (ended)
            return;
    }
}

// A finalizer still needs the local variable of a coroutine that ends while the
// collector works.
void test_finalizer_with_a_local_variable()
{
    for (int steps = 0;; ++steps)
    {
        lua_State* L = open_lua(
            "collectgarbage() collectgarbage('stop')\n"
            "routine = coroutine.create(function()\n"
            "  local variable = { value = 42 }\n"
            "  object(function() result = variable.value end)\n"
            "  coroutine.yield()\n"
            "end)\n"
            "coroutine.resume(routine)\n"
            "newer = {} for i = 1, 1000 do newer[i] = object() end\n"
            "function finish() coroutine.resume(routine) for i = 1, 100 do local t = { i, 'text' .. i } end end\n");
        bool ended = false;
        for (int step = 0; step != steps && !ended; ++step)
            ended = lua_gc(L, LUA_GCONESTEP, 0) == 1;
        lua_gc(L, LUA_GCSTOP, 0);
        call(L, "finish");
        lua_gc(L, LUA_GCCOLLECT, 0);
        lua_gc(L, LUA_GCCOLLECT, 0);
        require(number(L, "result") == 42, "a finalizer lost a local variable of a coroutine");
        lua_close(L);
        if (ended)
            return;
    }
}

// Both objects die together, and the finalizer of the newer one leads to the older one.
void test_finalizer_with_another_object()
{
    lua_State* L = open_lua(
        "collectgarbage() collectgarbage('stop') first = 0 second = 0\n"
        "do\n"
        "  local a = object(function() first = first + 1 end)\n"
        "  local weak = setmetatable({ a }, { __mode = 'v' })\n"
        "  others = {} for i = 1, 500 do others[i] = object() end\n"
        "  object(function() second = second + 1 kept = weak[1] and 1 or 0 return a end)\n"
        "end\n");
    lua_gc(L, LUA_GCCOLLECT, 0);
    require(number(L, "first") == 1 && number(L, "second") == 1, "a full collection skips a finalizer");
    require(number(L, "kept") == 0, "a finalizer finds a dead object in a weak table");
    lua_close(L);
}

lua_State* open_garbage()
{
    // The JIT compiler would remove tables that nobody uses.
    return open_lua("jit.off() keep = {} for i = 1, 40000 do keep[i] = { i } end collectgarbage()\n"
                    "function frame() for i = 1, 3000 do local t = { i, {} } end end\n");
}

// Starts a cycle and leaves it open.
void begin_cycle(lua_State* L, CLuaCollector& collector, const std::atomic_bool& drawing)
{
    lua_gc(L, LUA_GCSTOP, 0);
    int steps = 0;
    for (int frame = 0; frame != 200 && !steps; ++frame)
    {
        call(L, "frame");
        steps = collector.collect(L, drawing, 1);
        lua_gc(L, LUA_GCSTOP, 0);
    }
    require(steps == 1 && lua_gc(L, LUA_GCPHASE, 0) != LUA_GCPHASE_REST, "no cycle began");
}

// A script or the main thread ends the cycle that the second thread has begun.
void test_cycle_ended_by_others()
{
    lua_State* L = open_garbage();
    CLuaCollector collector;
    const std::atomic_bool drawing = true;
    begin_cycle(L, collector, drawing);
    lua_gc(L, LUA_GCCOLLECT, 0);
    require(collector.collect(L, drawing, 1875) == 0, "the collector does not rest after a cycle that others ended");
    lua_close(L);
}

// Loading a level leaves much garbage, and it must not count as alive.
void test_level_load()
{
    lua_State* L = open_garbage();
    const int live = lua_gc(L, LUA_GCCOUNT, 0);
    lua_gc(L, LUA_GCSTOP, 0);
    for (int frame = 0; frame != 200; ++frame)
        call(L, "frame");
    require(lua_gc(L, LUA_GCCOUNT, 0) > live * 5, "loading left no garbage");
    CLuaCollector collector;
    const std::atomic_bool drawing = true;
    require(collector.collect(L, drawing, 1875) > 0, "the collector rests after loading a level");
    for (int frame = 0; frame != 200; ++frame)
        collector.collect(L, drawing, 1875);
    require(lua_gc(L, LUA_GCCOUNT, 0) < live * 2, "garbage of the loading counts as alive");
    lua_close(L);
}

// What the scripts owe the collector must not become one long step.
void test_one_step_is_one_step()
{
    lua_State* L = open_garbage();
    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCRESTART, 0);
    lua_newuserdata(L, 4 << 20);
    lua_newuserdata(L, 8); // The debt is counted now.
    int steps = 0;
    while (lua_gc(L, LUA_GCONESTEP, 0) != 1)
        ++steps;
    require(steps > 100, "one step did the work of many");
    lua_close(L);
}

// The main thread already waits: one small step, and not the part that cannot be divided.
void test_main_thread_waits()
{
    lua_State* L = open_garbage();
    CLuaCollector collector;
    std::atomic_bool drawing = true;
    begin_cycle(L, collector, drawing);
    drawing = false;
    int frames = 0;
    for (; lua_gc(L, LUA_GCPHASE, 0) != LUA_GCPHASE_ATOMIC; ++frames)
        require(collector.collect(L, drawing, 1875) == 1, "more than one step while the main thread waits");
    require(frames > 10, "marking was not divided");
    require(collector.collect(L, drawing, 1875) == 0, "the undivided part began while the main thread waits");
    drawing = true;
    require(collector.collect(L, drawing, 1) == 1 && lua_gc(L, LUA_GCPHASE, 0) == LUA_GCPHASE_STEPS,
        "the undivided part does not begin with the drawing");
    lua_close(L);
}

// The undivided part waits for the next drawing. Until then compiled code must not begin it
// on the main thread, however often it leaves a trace.
void test_traces_leave_the_undivided_part()
{
    lua_State* L = open_lua(
        "keep = {} for i = 1, 40000 do keep[i] = { i } end\n"
        "collectgarbage() collectgarbage('stop')\n"
        "local function branches(n) local sum = 0 for i = 1, n do\n"
        "  if i % 7 == 0 then sum = sum + 3 elseif i % 5 == 0 then sum = sum - 1 else sum = sum + i % 3 end end return sum end\n"
        "function compiled() local sum = 0 for i = 1, 300 do sum = sum + branches(i) end return sum end\n"
        "compiled() compiled()\n"
        "assert(jit.status())\n");
    CLuaCollector collector;
    std::atomic_bool drawing = true;
    for (int step = 0; lua_gc(L, LUA_GCPHASE, 0) != LUA_GCPHASE_ATOMIC; ++step)
    {
        require(step < 100000, "marking does not end");
        lua_gc(L, LUA_GCONESTEP, 0);
    }
    drawing = false;
    require(collector.collect(L, drawing, 1875) == 0, "the undivided part began while the main thread waits");
    call(L, "compiled");
    require(lua_gc(L, LUA_GCPHASE, 0) == LUA_GCPHASE_ATOMIC, "compiled code began the undivided part");

    // When the scripts have to help, they still do.
    lua_gc(L, LUA_GCRESTART, 0);
    lua_register(L, "garbage", [](lua_State* state) { lua_newuserdata(state, 4096); return 0; });
    require(luaL_dostring(L, "for i = 1, 5000 do garbage() compiled() if i > 50 then break end end") == 0, "the script fails");
    require(lua_gc(L, LUA_GCPHASE, 0) != LUA_GCPHASE_ATOMIC, "the scripts do not help any more");
    lua_close(L);
}

// Much more is alive than after the last cycle. When the cycle that finds this ends, the
// collector rests, and the scripts do not begin the next one.
void test_more_is_alive()
{
    lua_State* L = open_lua(
        "jit.off() collectgarbage() keep = {}\n"
        "function grow() for i = 1, 600000 do keep[#keep + 1] = { i } end end\n"
        "function little() for i = 1, 20 do local t = { i } end end\n");
    CLuaCollector collector;
    const std::atomic_bool drawing = true;
    while (lua_gc(L, LUA_GCPHASE, 0) != LUA_GCPHASE_REST)
        lua_gc(L, LUA_GCONESTEP, 0);
    collector.collect(L, drawing, 0); // It knows the small size now.
    lua_gc(L, LUA_GCSTOP, 0);
    call(L, "grow");
    int frames = 0;
    do
        require(++frames < 1000, "the cycle does not end");
    while (collector.collect(L, drawing, 100000) && lua_gc(L, LUA_GCPHASE, 0) != LUA_GCPHASE_REST);
    for (int frame = 0; frame != 5; ++frame)
    {
        call(L, "little");
        require(lua_gc(L, LUA_GCPHASE, 0) == LUA_GCPHASE_REST, "the scripts begin a cycle at once");
        require(collector.collect(L, drawing, 1875) == 0, "the collector does not rest");
    }
    lua_close(L);
}
} // namespace lua_collector_tests

int LuaCollectorTests(int, char**)
{
    using namespace lua_collector_tests;

    test_long_play(50 * 1024, 90, true);
    test_long_play(50 * 1024, 400, true);
    test_long_play(8 * 1024, 90, true);
    for (int garbage : {700, 1000, 1500})
        test_long_play(50 * 1024, garbage, true);
    test_long_play(50 * 1024, 20000, false);
    test_frames(false);
    test_frames(true);
    test_long_frames(3, 100);
    test_long_frames(200, 400);
    test_long_frames(500, 2000);
    test_order(false);
    test_order(true);
    test_close();
    test_finalizer_with_a_local_variable();
    test_finalizer_with_another_object();
    test_cycle_ended_by_others();
    test_level_load();
    test_one_step_is_one_step();
    test_main_thread_waits();
    test_more_is_alive();
    test_traces_leave_the_undivided_part();
    std::puts("PASS");
    return 0;
}
