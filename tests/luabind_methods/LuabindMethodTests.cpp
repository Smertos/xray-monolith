#include "xrCore.h"

#include "lua.hpp"
#include <luabind/luabind.hpp>

namespace
{
struct Counter
{
    virtual ~Counter() = default;
    void add(int value) { total += value; }
    void add(const char* text) { total += static_cast<int>(std::string(text).size()); }
    int get() const { return total; }
    virtual int step() { return 1; }
    int total = 0;
};

struct CounterWrapper : Counter, luabind::wrap_base
{
    int step() override { return luabind::call_member<int>(this, "step"); }
    static int step_static(Counter* self) { return self->Counter::step(); }
};

int twice(Counter* counter) { return counter->total * 2; }

// Stands for CScriptEngine::lua_error_not_crash().
int callback_count = 0;
void count_callback(lua_State*) { ++callback_count; }
int callbacks() { return callback_count; }

struct Named
{
    explicit Named(int) {}
    explicit Named(const char*) {}
};
struct Abstract {};

int pick(int) { return 1; }
int pick(const char*) { return 2; }

int step_twice(Counter* counter) { return counter->step() + counter->step(); }

// Covers bound methods, overloads, free functions as methods, the default of a
// virtual method, and arguments that match no overload of a method, constructor
// or free function: the engine callback runs once, and the error names the
// script line.
const char* const script = R"(
    local c = Counter()
    c:add(5)
    c:add("abc")
    assert(c:get() == 8)
    assert(c:twice() == 16)
    assert(c:step() == 1)
    local function unmatched(call, expected)
        local before = callbacks()
        local ok, message = pcall(call)
        assert(not ok and message:find("^test.lua:%d+: " .. expected .. " matched the arguments$"), message)
        assert(callbacks() == before + 1)
    end
    unmatched(function() c:add({}) end, "no overload of 'Counter:add'")
    assert(c:get() == 8)

    Named(1)
    Named("a")
    unmatched(function() Named({}) end, "no constructor of 'Named'")
    unmatched(function() Named() end, "no constructor of 'Named'")
    unmatched(function() Abstract() end, "no constructor of 'Abstract'")
    class "Derived" (Named)
    function Derived:__init(value) super(value) end
    Derived(1)
    unmatched(function() Derived({}) end, "no constructor of 'Named'")
    collectgarbage()

    assert(pick(1) == 1 and pick("a") == 2)
    unmatched(function() pick({}) end, "no overload of 'pick'")

    class "Fast" (Counter)
    function Fast:__init() super() end
    function Fast:step() return Counter.step(self) + 9 end
    local f = Fast()
    assert(f:step() == 10)
    assert(step_twice(f) == 20)
)";
} // namespace

int main()
{
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    luabind::open(L);

    using namespace luabind;
    module(L)[
        class_<Counter, CounterWrapper>("Counter")
            .def(constructor<>())
            .def("add", static_cast<void (Counter::*)(int)>(&Counter::add))
            .def("add", static_cast<void (Counter::*)(const char*)>(&Counter::add))
            .def("get", &Counter::get)
            .def("twice", &twice)
            .def("step", &Counter::step, &CounterWrapper::step_static),
        class_<Named>("Named").def(constructor<int>()).def(constructor<const char*>()),
        class_<Abstract>("Abstract"),
        def("pick", static_cast<int (*)(int)>(&pick)),
        def("pick", static_cast<int (*)(const char*)>(&pick)),
        def("step_twice", &step_twice),
        def("callbacks", &callbacks)
    ];
    set_error_callback_not_crash(&count_callback);

    if (luaL_loadbuffer(L, script, std::strlen(script), "@test.lua") || lua_pcall(L, 0, 0, 0))
    {
        std::fprintf(stderr, "%s\n", lua_tostring(L, -1));
        return 1;
    }
    lua_close(L);
    return 0;
}
