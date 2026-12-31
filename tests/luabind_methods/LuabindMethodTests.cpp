#include "xrCore.h"

#include "lua.hpp"
#include <luabind/luabind.hpp>
#include <luabind/adopt_policy.hpp>
#include <luabind/dependency_policy.hpp>
#include <luabind/iterator_policy.hpp>
#include <luabind/operator.hpp>
#include <luabind/out_value_policy.hpp>
#include <luabind/return_reference_to_policy.hpp>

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

// Stands for CScriptEngine::lua_error(), which gets the message on top.
int error_count = 0;
std::string error_message;
void count_error(lua_State* L)
{
    ++error_count;
    const char* message = lua_tostring(L, -1);
    error_message = message ? message : "";
}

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

enum Color { red = 1, green = 2 };

struct Point
{
    float x = 1, y = 2;
    Point() = default;
    Point(float x_, float y_) : x(x_), y(y_) {}
    bool operator==(const Point& other) const { return x == other.x && y == other.y; }
    Point operator+(const Point& other) const { return Point(x + other.x, y + other.y); }
};

// Is trivial, so a constructor binding leaves the new object as it is, unless
// the argument is another object of the type.
struct Plain { int value; };

struct Padding { virtual ~Padding() = default; int padding = 7; };

int live_items = 0;
struct Item
{
    explicit Item(int id_ = 0) : id(id_) { ++live_items; }
    Item(const Item& other) : id(other.id) { ++live_items; }
    ~Item() { --live_items; }
    int id;
};
int items() { return live_items; }

struct Lists
{
    std::vector<int> numbers = {3, 1, 2};
    std::vector<int> none;
    std::vector<Point> path = {Point(1, 2), Point(3, 4)};

    const std::vector<int>& const_numbers() const { return numbers; }
    std::vector<int>& mutable_numbers() { return numbers; }
    const std::vector<int>& empty() const { return none; }
    const std::vector<Point>& const_path() const { return path; }
    std::vector<Point>& mutable_path() { return path; }
};

// Covers return_stl_iterator for const, mutable and empty containers.
const char* const iterator_script = R"(
    local lists = Lists()
    local function join(...)
        local result = ""
        for value in ... do result = result .. tostring(value) .. " " end
        return result
    end
    assert(join(lists:const_numbers()) == "3 1 2 ")
    assert(join(lists:mutable_numbers()) == "3 1 2 ")
    assert(join(lists:empty()) == "")

    local sum = 0
    for point in lists:const_path() do sum = sum + point.x * point.y end
    for point in lists:mutable_path() do sum = sum + point.x * point.y end
    assert(sum == 28)

    -- each loop has its own position, and the end is stable
    local first, second = lists:const_numbers(), lists:const_numbers()
    assert(first() == 3 and first() == 1 and second() == 3 and first() == 2)
    assert(first() == nil and first() == nil and second() == 1)
)";

// Each method takes or returns one kind of value.
struct Values : Padding, Counter
{
    std::string log;
    int number = 3;
    float real = 0.5f;
    bool flag = false;
    const char* text = "text";
    Color color = green;
    Point point;
    Item* owned = nullptr;
    luabind::functor<int> callback;
    luabind::object object;

    ~Values() override { delete owned; }

    const char* mixed(int a, unsigned b, float c, bool d, const char* e, u16 f, Color g)
    {
        static char result[128];
        std::snprintf(result, sizeof(result), "%d %u %g %d %s %u %d", a, b, c, d, e, unsigned(f), int(g));
        return result;
    }
    float pointer(Point* p) { return p ? p->x : -1; }
    float const_pointer(const Point* p) const { return p ? p->y : -2; }
    void reference(Point& p) const noexcept { p.x += 10; }
    float const_reference(const Point& p) { return p.x + p.y; }
    float value(Point p) { p.x = 100; return p.y; }
    Point return_value() const { return point; }
    Point& return_reference() { return point; }
    const Point& return_const_reference() const { return point; }
    Point* return_pointer() { return &point; }
    Point* depend(Counter*) { return &point; }
    const Point* return_const_pointer() const { return &point; }
    Point* return_null() { return nullptr; }
    Color return_color(Color c) const { return c == red ? green : red; }
    void set_callback(const luabind::functor<int>& f) { callback = f; }
    void set_callback_value(luabind::functor<int> f) { callback = f; }
    int run_callback(int a, const char* b) { return callback(a, b, &point); }
    void set_object(luabind::object o) { object = o; }
    luabind::object get_object() const { return object; }
    int kind(Point&) { return 1; }
    int kind(Counter*) { return 2; }
    int kind(const luabind::functor<void>&) { return 3; }
    int kind(const char*) { return 4; }
    int kind(float, float) { return 5; }
    int kind(luabind::object) const { return 6; }
    void output(int in, int& out, float& in_out) { out = in * 2; in_out += 1; }
    void own(Item* item) { delete owned; owned = item; }
    int get_number() const { return number; }
    void set_number(int value) { number = value; }
    Values& chain(int value) { number += value; return *this; }
};

float free_real(const Values* values) { return values->real; }
void set_free_real(Values* values, float value) { values->real = value; }
Item* make_item(int id) { return new (luabind::call_allocator(nullptr, sizeof(Item))) Item(id); }
const char* pair(const char* a, const char* b)
{
    static std::string result;
    result = std::string(a) + "+" + b;
    return result.c_str();
}
void swap_values(int a, int& b, float& c) { b = a + 1; c *= 2; }
int call_back(const luabind::functor<int>& f, const Point& p) { return f(p, 4, "s", true) + 1; }
int call_twice(const luabind::functor<int>& f)
{
    const int first = f(1);
    f(100); // the result is not used
    return first + int(f(2));
}
void call_void(const luabind::functor<void>& f, Counter* counter) { f(counter, 5); f(); }
int call_global(lua_State* L, int value) { luabind::call_function<void>(L, "global_void", value); return luabind::call_function<int>(L, "global_add", value, 2); }
int call_object(const luabind::object& o) { return luabind::call_member<int>(o, "method", 3) + luabind::object_cast<int>(o["field"]); }

struct Shape
{
    Shape(int sides_, const char* name_) : sides(sides_), name(name_) {}
    virtual ~Shape() = default;
    virtual int area(int scale, const Point& p) { return sides * scale + int(p.x); }
    virtual void rename(const char* value) { name = value; }
    int sides;
    int width = 1; // scripts can write it
    std::string name;
};
struct ShapeWrapper : Shape, luabind::wrap_base
{
    ShapeWrapper(int sides_, const char* name_) : Shape(sides_, name_) {}
    int area(int scale, const Point& p) override { return luabind::call_member<int>(this, "area", scale, p); }
    static int area_static(Shape* self, int scale, const Point& p) { return self->Shape::area(scale, p); }
    void rename(const char* value) override { luabind::call_member<void>(this, "rename", value); }
    static void rename_static(Shape* self, const char* value) { self->Shape::rename(value); }
};
void store_sides(Shape* shape, int value)
{
    if (const auto script = dynamic_cast<const luabind::wrap_base*>(shape)) script->store_member("sides", value);
}
void store_width(Shape* shape, int value)
{
    if (const auto script = dynamic_cast<const luabind::wrap_base*>(shape)) script->store_member("width", value);
}
void drop_sides(Shape* shape, int value)
{
    if (const auto script = dynamic_cast<const luabind::wrap_base*>(shape)) script->drop_member("sides", value);
}
int area_of(Shape* shape) { shape->rename("renamed"); return shape->area(2, Point(5, 6)) + int(shape->name.size()); }

// Covers each way of passing and returning a value, the choice between
// overloads, policies, properties, inheritance with a pointer offset,
// constructors with arguments, and calls from C++ to Lua.
const char* const value_script = R"(
    local v = Values()
    local p = Point(3, 4)
    assert(v:mixed(-1.5, 2, 0.25, true, "s", 70000 - 65536, 2) == "-1 2 0.25 1 s 4464 2")
    assert(v:mixed(nil, nil, nil, nil, "", nil, 1) == "0 0 0 0  0 1")
    assert(v:pointer(p) == 3 and v:pointer(nil) == -1)
    assert(v:const_pointer(p) == 4 and v:const_pointer(nil) == -2)
    v:reference(p)
    assert(p.x == 13 and v:const_reference(p) == 17 and v:value(p) == 4 and p.x == 13)
    v:return_value().x = 50
    assert(v.point.x == 1)
    v:return_reference().x = 51
    assert(v.point.x == 51)
    v:return_pointer().y = 52
    assert(v:return_const_reference().y == 52 and v:return_const_pointer().x == 51)
    assert(v:return_null() == nil)
    assert(v:return_color(Values.red) == Values.green and v:return_color(2) == 1)

    v:set_callback(function(a, b, q) return a + #b + q.x end)
    assert(v:run_callback(1, "abc") == 55)
    v:set_callback_value(function() return 9 end)
    assert(v:run_callback(1, "abc") == 9)
    local t = {}
    v:set_object(t)
    assert(v:get_object() == t)

    assert(v:kind(p) == 1 and v:kind(v) == 2 and v:kind(function() end) == 3)
    assert(v:kind("a") == 4 and v:kind(1, 2) == 5 and v:kind({}) == 6 and v:kind(1) == 6)
    assert(v:kind(v:return_const_pointer()) == 6)

    local out, in_out = v:output(4, 0.5)
    assert(out == 8 and in_out == 1.5)
    local b, c = swap_values(4, 1.5)
    assert(b == 5 and c == 3)
    assert(pair("a", "b") == "a+b")

    -- methods and fields of the second base
    v:add(5)
    assert(v:get() == 5 and v.total == 5 and v:twice() == 10 and v.padding == 7)
    v.total = 6
    assert(v:get() == 6 and v:step() == 1)

    v.number = 11
    assert(v.number == 11 and v.number_property == 11 and v.number_readonly == 11)
    v.number_property = 12
    assert(v.number == 12)
    assert(v:chain(1):chain(2) == v and v.number == 15)
    v.free_real = 2.5
    assert(v.free_real == 2.5 and v.real == 2.5 and v.real_only == 2.5)
    v.flag = true
    v.color = Values.red
    assert(v.flag == true and v.color == 1 and v.text == "text")
    v.point = Point(8, 9)
    assert(v.point.x == 8 and v.point == Point(8, 9) and not (v.point == p))
    assert((v.point + Point(1, 1)).y == 10)

    assert(Point().x == 1)
    local q = Plain()
    q.value = 77
    assert(Plain(q).value == 77)

    local start = items()
    local item = make_item(5)
    assert(item.id == 5 and items() == start + 1)
    v:own(Item(6))
    assert(items() == start + 2 and v.owned.id == 6)
    item = nil
    collectgarbage() collectgarbage()
    assert(items() == start + 1)

    assert(call_back(function(p2, a, s, f) return p2.x + a + #s + (f and 1 or 0) end, Point(2, 3)) == 9)
    local calls = 0
    assert(call_twice(function(n) calls = calls + 1 return n * 10 end) == 30 and calls == 3)
    local seen = {}
    call_void(function(counter, n) seen[#seen + 1] = counter and counter:get() + n or "none" end, v)
    assert(seen[1] == 11 and seen[2] == "none")
    function global_void(n) global_value = n end
    function global_add(a, b2) return a + b2 end
    assert(call_global(40) == 42 and global_value == 40)
    class "Object"
    function Object:__init() self.field = 5 end
    function Object:method(n) return n * self.field end
    assert(call_object(Object()) == 20)

    local s = Shape(4, "square")
    assert(s:area(10, Point(1, 1)) == 41 and s.sides == 4)
    assert(area_of(s) == 20)
    class "Circle" (Shape)
    function Circle:__init(n) super(n, "circle") end
    function Circle:area(scale, point) return Shape.area(self, scale, point) + 1000 end
    function Circle:rename(value) Shape.rename(self, value .. "!") end
    assert(area_of(Circle(1)) == 1015)

    -- no overload has these arguments
    assert(not pcall(v.kind))
    assert(not pcall(function() v:kind(1, 2, 3) end))
)";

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

bool check(bool condition, const char* what)
{
    if (!condition)
        std::fprintf(stderr, "FAIL: %s\n", what);
    return condition;
}

// A Lua error inside a functor call: the error callback runs once and sees the
// message, and the call leaves nothing on the stack. The engine stops there, so
// this matters to callbacks that continue.
bool functor_errors_are_reported_once(lua_State* L)
{
#ifndef NDEBUG
    // Such a call ends in an assertion.
    (void)L;
    return true;
#else
    if (luaL_dostring(L, "function broken(a) broken_calls = (broken_calls or 0) + 1 error('broken ' .. a, 0) end "
                         "function working(a) return a + 1 end"))
        return check(false, lua_tostring(L, -1));
    luabind::set_error_callback(&count_error);
    bool ok = true;
    {
        const luabind::functor<int> with_result(L, "broken");
        const luabind::functor<void> without_result(L, "broken");
        const luabind::functor<int> working(L, "working");
        // A value of the caller, which must stay on top.
        lua_pushinteger(L, 4711);
        const int top = lua_gettop(L);
        const auto balanced = [&] { return lua_gettop(L) == top && lua_tointeger(L, -1) == 4711; };

        error_count = 0;
        const int result = with_result(1);
        ok &= check(error_count == 1 && error_message == "broken 1", "a used result: error callback");
        ok &= check(result == 0, "a used result: value");
        ok &= check(balanced(), "a used result: stack");

        with_result(2);
        ok &= check(error_count == 2 && error_message == "broken 2", "an unused result: error callback");
        ok &= check(balanced(), "an unused result: stack");

        without_result(3);
        ok &= check(error_count == 3 && error_message == "broken 3", "no result: error callback");
        ok &= check(balanced(), "no result: stack");

        const int sum = working(5);
        ok &= check(sum == 6 && error_count == 3 && balanced(), "a call after an error");

        lua_getglobal(L, "broken_calls");
        ok &= check(lua_tointeger(L, -1) == 3, "each function runs once");
        lua_pop(L, 2);
    }
    luabind::set_error_callback(nullptr);
    return ok;
#endif
}

// Most objects of the game scripts only point to an engine object. The collector does not
// call their finalizer, until they hold something that must be released.
const char* const pointer_script = R"(
    local v = Values()

    -- One collection frees an object without a finalizer, and a finalizer delays that.
    local function left_after_one_collection(make)
        for i = 1, 5 do collectgarbage() end
        local before = collectgarbage('count')
        collectgarbage('stop')
        for i = 1, 2000 do make() end
        collectgarbage()
        return collectgarbage('count') - before
    end
    for _, name in ipairs{ 'return_pointer', 'return_const_pointer', 'return_reference', 'return_const_reference' } do
        assert(left_after_one_collection(function() return v[name](v) end) < 20, name)
    end
    assert(left_after_one_collection(function() return v:return_value() end) > 100)
    assert(left_after_one_collection(function() v:return_pointer().extra = 1 end) > 100)
    local pointer = v:return_pointer()
    assert(pointer.x and pointer == v:return_pointer() and (pointer + pointer).x == 2 * pointer.x)

    -- The saved games of the stock scripts need this: a hook for one object is there for all.
    getmetatable(Point()).__persist = 'hook'
    assert(getmetatable(v:return_pointer()).__persist == 'hook' and getmetatable(v:return_const_reference()).__persist == 'hook')

    -- a member that only this object has
    local weak = setmetatable({}, { __mode = 'v' })
    local function collected() for i = 1, 3 do collectgarbage() end return next(weak) == nil end
    do
        local pointer = v:return_pointer()
        weak[1] = { 'member' }
        pointer.extra = weak[1]
        assert(not collected() and pointer.extra[1] == 'member')
    end
    pointer = nil
    assert(collected(), 'a pointer does not release its members')

    -- an object that must live as long as the pointer
    do
        local other = Counter()
        weak[1] = other
        local pointer = v:depend(other)
        other = nil
        assert(not collected() and pointer.x)
    end
    assert(collected(), 'a pointer does not release its dependency')
)";

// The engine can store a number in an object of a script class. Scripts find it before the
// property of that name, but a value of the object or its class goes first.
const char* const stored_number_script = R"(
    class "Square" (Shape)
    function Square:__init() super(4, "square") self.own = 1 end
    local a, b = Square(), Square()
    store_sides(a, 6)
    assert(a.sides == 6 and a.own == 1 and b.sides == 4)
    drop_sides(a, 5)
    assert(a.sides == 6)
    drop_sides(a, 6)
    assert(a.sides == 4 and a.own == 1)

    Square.sides = 9
    store_sides(a, 6)
    assert(a.sides == 9)
    Square.sides = nil
    assert(a.sides == 4)

    -- a property that scripts can write
    store_width(a, 7)
    assert(a.width == 1)
    a.width = 2
    assert(a.width == 2)

    local engine_object = Shape(5, "engine")
    store_sides(engine_object, 6)
    drop_sides(engine_object, 5)
    assert(engine_object.sides == 5 and _G.sides == nil)
)";

int finalized_pointers = 0;
int finalize_pointer(lua_State*) { ++finalized_pointers; return 0; }

// A dying object leads to a dead one without a finalizer, brings it back and gives it
// something to release. Then its finalizer has to run, and only once.
bool a_pointer_can_come_back()
{
    bool ok = true;
    for (const char* end : {"later", "at the end of the state", "held by its first finalizer"})
    {
        lua_State* L = luaL_newstate();
        luaL_openlibs(L);
        finalized_pointers = 0;
        lua_register(L, "pointer", [](lua_State* state) {
            lua_newuserdata(state, 8);
            lua_newtable(state);
            lua_pushcfunction(state, &finalize_pointer);
            lua_setfield(state, -2, "__gc");
            lua_setmetatable(state, -2);
            lua_setfinalizer(state, -1, 0);
            return 1;
        });
        lua_register(L, "needs_finalizer", [](lua_State* state) { lua_setfinalizer(state, 1, 1); return 0; });
        lua_register(L, "object", [](lua_State* state) {
            lua_newuserdata(state, 8);
            lua_newtable(state);
            lua_pushvalue(state, 1);
            lua_setfield(state, -2, "__gc");
            lua_setmetatable(state, -2);
            return 1;
        });
        lua_pushstring(L, end);
        lua_setglobal(L, "stage");
        const char* const text = "collectgarbage() collectgarbage('stop')\n"
            "weak = setmetatable({}, { __mode = 'v' })\n"
            "do local p = pointer() weak[1] = p\n"
            "   object(function() seen = weak[1] ~= nil needs_finalizer(p) kept = p end) end\n"
            "if stage == 'at the end of the state' then return end\n"
            "collectgarbage() assert(kept and not seen, 'the finalizer did not run, or a weak table kept a dead object')\n"
            "collectgarbage() collectgarbage()\n"
            "if stage == 'later' then kept = nil collectgarbage() collectgarbage() collectgarbage() end";
        if (luaL_dostring(L, text))
            ok &= check(false, lua_tostring(L, -1));
        ok &= check(finalized_pointers == (std::strcmp(end, "later") == 0 ? 1 : 0), "the finalizer runs at the wrong time");
        lua_close(L);
        ok &= check(finalized_pointers == 1, end);
    }

    // Switching it off and on again must not let a finalizer run twice.
    lua_State* L = luaL_newstate();
    finalized_pointers = 0;
    lua_newuserdata(L, 8);
    lua_newtable(L);
    lua_pushcfunction(L, [](lua_State* state) {
        lua_setfinalizer(state, 1, 0);
        lua_setfinalizer(state, 1, 1);
        return finalize_pointer(state);
    });
    lua_setfield(L, -2, "__gc");
    lua_setmetatable(L, -2);
    lua_pop(L, 1);
    for (int collection = 0; collection != 3; ++collection)
        lua_gc(L, LUA_GCCOLLECT, 0);
    lua_close(L);
    ok &= check(finalized_pointers == 1, "a finalizer that was switched off and on runs twice");
    return ok;
}

// luabind remembers where it found a class. This must not outlive the state, and a
// class can be registered after the first search for it.
bool classes_belong_to_their_state()
{
    using luabind::detail::class_registry;
    bool ok = true;
    const auto open = [&](bool with_item) {
        lua_State* L = luaL_newstate();
        luabind::open(L);
        class_registry* registry = class_registry::get_registry(L);
        ok &= check(!registry->find_class(LUABIND_TYPEID(Item)), "a new state knows a class of another state");
        if (with_item)
            luabind::module(L)[luabind::class_<Item>("Item").def(luabind::constructor<int>())];
        lua_State* coroutine = lua_newthread(L);
        ok &= check(class_registry::get_registry(coroutine) == registry, "a coroutine has other classes than its state");
        ok &= check((registry->find_class(LUABIND_TYPEID(Item)) != nullptr) == with_item, "a class that was registered late");
        return L;
    };
    for (int round = 0; ok && round != 20; ++round)
    {
        lua_State* first = open(round % 2 == 0);
        lua_State* second = open(round % 2 != 0);
        const auto item = [](lua_State* L) { return class_registry::get_registry(L)->find_class(LUABIND_TYPEID(Item)) != nullptr; };
        ok &= check(item(first) != item(second) && item(first) == (round % 2 == 0), "two states share their classes");
        lua_close(second);
        ok &= check(item(first) == (round % 2 == 0), "closing one state changes the other");
        lua_close(first);
        lua_State* plain = luaL_newstate(); // Has perhaps the address of a closed state, but no luabind.
        ok &= check(!class_registry::get_registry(plain), "a state without luabind has classes");
        lua_close(plain);
    }
    return ok;
}
} // namespace

int main()
{
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    luabind::open(L);

    using namespace luabind;
    module(L)[(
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
    )];
    module(L)[(
        class_<Point>("Point")
            .def(constructor<>())
            .def(constructor<float, float>())
            .def(const_self == other<const Point&>())
            .def(const_self + other<const Point&>())
            .def_readwrite("x", &Point::x)
            .def_readwrite("y", &Point::y),
        class_<Plain>("Plain")
            .def(constructor<>())
            .def(constructor<const Plain&>())
            .def_readwrite("value", &Plain::value),
        class_<Item>("Item").def(constructor<int>()).def_readonly("id", &Item::id),
        class_<Padding>("Padding").def_readonly("padding", &Padding::padding),
        class_<Values, bases<Padding, Counter>>("Values")
            .enum_("Color")[(value("red", int(red)), value("green", int(green)))]
            .def(constructor<>())
            .def("mixed", &Values::mixed)
            .def("pointer", &Values::pointer)
            .def("const_pointer", &Values::const_pointer)
            .def("reference", &Values::reference)
            .def("const_reference", &Values::const_reference)
            .def("value", &Values::value)
            .def("return_value", &Values::return_value)
            .def("return_reference", &Values::return_reference)
            .def("return_const_reference", &Values::return_const_reference)
            .def("return_pointer", &Values::return_pointer)
            .def("depend", &Values::depend, dependency<0, 2>())
            .def("return_const_pointer", &Values::return_const_pointer)
            .def("return_null", &Values::return_null)
            .def("return_color", &Values::return_color)
            .def("set_callback", &Values::set_callback)
            .def("set_callback_value", &Values::set_callback_value)
            .def("run_callback", &Values::run_callback)
            .def("set_object", &Values::set_object)
            .def("get_object", &Values::get_object)
            .def("kind", static_cast<int (Values::*)(Point&)>(&Values::kind))
            .def("kind", static_cast<int (Values::*)(Counter*)>(&Values::kind))
            .def("kind", static_cast<int (Values::*)(const functor<void>&)>(&Values::kind))
            .def("kind", static_cast<int (Values::*)(const char*)>(&Values::kind))
            .def("kind", static_cast<int (Values::*)(float, float)>(&Values::kind))
            .def("kind", static_cast<int (Values::*)(object) const>(&Values::kind))
            .def("output", &Values::output, pure_out_value<3>() + out_value<4>())
            .def("own", &Values::own, adopt<2>())
            .def("chain", &Values::chain, return_reference_to<1>())
            .def_readwrite("total", static_cast<int Values::*>(&Values::total))
            .def_readwrite("number", &Values::number)
            .def_readonly("number_readonly", &Values::number)
            .property("number_property", &Values::get_number, &Values::set_number)
            .property("free_real", &free_real, &set_free_real)
            .property("real_only", &free_real)
            .def_readonly("real", &Values::real)
            .def_readwrite("flag", &Values::flag)
            .def_readonly("text", &Values::text)
            .def_readwrite("color", &Values::color)
            .def_readwrite("point", &Values::point)
            .def_readonly("owned", &Values::owned),
        class_<Shape, ShapeWrapper>("Shape")
            .def(constructor<int, const char*>())
            .def("area", &Shape::area, &ShapeWrapper::area_static)
            .def("rename", &Shape::rename, &ShapeWrapper::rename_static)
            .def_readonly("sides", &Shape::sides)
            .def_readwrite("width", &Shape::width),
        def("items", &items),
        def("make_item", &make_item, adopt<result>()),
        def("pair", &pair),
        def("swap_values", &swap_values, pure_out_value<2>() + out_value<3>()),
        def("call_back", &call_back),
        def("call_twice", &call_twice),
        def("call_void", &call_void),
        def("call_global", &call_global, raw<1>()),
        def("call_object", &call_object),
        def("area_of", &area_of),
        def("store_sides", &store_sides),
        def("store_width", &store_width),
        def("drop_sides", &drop_sides)
    )];
    module(L)[
        class_<Lists>("Lists")
            .def(constructor<>())
            .def("const_numbers", &Lists::const_numbers, return_stl_iterator)
            .def("mutable_numbers", &Lists::mutable_numbers, return_stl_iterator)
            .def("empty", &Lists::empty, return_stl_iterator)
            .def("const_path", &Lists::const_path, return_stl_iterator)
            .def("mutable_path", &Lists::mutable_path, return_stl_iterator)
    ];
    set_error_callback_not_crash(&count_callback);

    for (const char* text : {script, value_script, stored_number_script, iterator_script, pointer_script})
    {
        if (luaL_loadbuffer(L, text, std::strlen(text), "@test.lua") || lua_pcall(L, 0, 0, 0))
        {
            std::fprintf(stderr, "%s\n", lua_tostring(L, -1));
            return 1;
        }
    }
    bool ok = functor_errors_are_reported_once(L);
    // an object that C++ has created and that scripts do not know
    ShapeWrapper unknown(3, "unknown");
    const int top = lua_gettop(L);
    store_sides(&unknown, 6);
    drop_sides(&unknown, 6);
    ok &= check(lua_gettop(L) == top, "storing a number in an object without scripts changes the stack");
    lua_close(L);
    ok &= classes_belong_to_their_state();
    ok &= a_pointer_can_come_back();
    return ok ? 0 : 1;
}
