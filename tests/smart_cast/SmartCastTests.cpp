// smart_cast remembers its results. They have to be those of dynamic_cast.
#include "../../src/xrServerEntities/smart_cast.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <typeinfo>
#include <vector>

namespace smart_cast_tests
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::_Exit(EXIT_FAILURE);
}

struct Object { virtual ~Object() = default; int object = 0; };
struct Sound { virtual ~Sound() = default; int sound = 0; };
struct Item { virtual ~Item() = default; int item = 0; };
struct Unused { virtual ~Unused() = default; };

struct Alive : Object, Sound { int alive = 0; };
struct Weapon : Object, Item { int weapon = 0; };
struct Shared : virtual Object { int shared = 0; };
struct Left : Shared { int left = 0; };
struct Right : virtual Object, Sound { int right = 0; };
struct Diamond : Left, Right, Item { int diamond = 0; };
struct TwoSounds : Alive, Right { int two = 0; }; // Two objects of class Sound and of class Object
struct Hidden : Object, private Item { int hidden = 0; };

template <int Number>
struct Many : Object, Item { int many[Number + 1] = {}; };
template <int Number>
struct ManyAlone : Object { int many[Number + 1] = {}; };

template <typename To, typename From>
void same(From* object)
{
    require(smart_cast<To*>(object) == dynamic_cast<To*>(object), typeid(To).name());
    const From* constant = object;
    require(smart_cast<const To*>(constant) == dynamic_cast<const To*>(constant), "a cast of a constant object");
}

template <typename From>
void check(From* object)
{
    same<Object>(object), same<Sound>(object), same<Item>(object), same<Unused>(object);
    same<Alive>(object), same<Weapon>(object), same<Shared>(object), same<Left>(object);
    same<Right>(object), same<Diamond>(object), same<TwoSounds>(object), same<Hidden>(object);
    same<Many<3>>(object), same<ManyAlone<4>>(object);
    require(smart_cast<void*>(object) == dynamic_cast<void*>(object), "the start of the whole object");
}

// The same cast has another result while a base class is built or destroyed.
struct Built : Object, Sound
{
    Built() { look(); }
    ~Built() override { look(); }
    void look() { same<Item>(static_cast<Object*>(this)), same<Built>(static_cast<Sound*>(this)); }
};
struct BuiltItem : Built, Item {};

template <int... Numbers>
std::vector<std::unique_ptr<Object>> many_classes(std::integer_sequence<int, Numbers...>)
{
    std::vector<std::unique_ptr<Object>> objects;
    (objects.push_back(std::make_unique<Many<Numbers>>()), ...);
    (objects.push_back(std::make_unique<ManyAlone<Numbers>>()), ...);
    return objects;
}

void check_all()
{
    Object object;
    Alive alive;
    Weapon weapon;
    Shared shared;
    Left left;
    Right right;
    Diamond diamond;
    TwoSounds two;
    Hidden hidden;
    // More classes than one cast can remember
    const auto many = many_classes(std::make_integer_sequence<int, 40>());
    for (int round = 0; round != 200; ++round)
    {
        for (Object* pointer : {&object, static_cast<Object*>(&alive), static_cast<Object*>(&weapon),
                 static_cast<Object*>(&shared), static_cast<Object*>(&left), static_cast<Object*>(&right),
                 static_cast<Object*>(&diamond), static_cast<Object*>(static_cast<Alive*>(&two)),
                 static_cast<Object*>(static_cast<Right*>(&two)), static_cast<Object*>(&hidden), static_cast<Object*>(nullptr)})
            check(pointer);
        for (Sound* pointer : {static_cast<Sound*>(&alive), static_cast<Sound*>(&right), static_cast<Sound*>(&diamond),
                 static_cast<Sound*>(static_cast<Alive*>(&two)), static_cast<Sound*>(static_cast<Right*>(&two))})
            check(pointer);
        for (Item* pointer : {static_cast<Item*>(&weapon), static_cast<Item*>(&diamond)})
            check(pointer);
        for (const auto& pointer : many)
            check(pointer.get());
        BuiltItem built;
        same<Item>(static_cast<Object*>(&built));
    }
}
} // namespace smart_cast_tests

int SmartCastTests(int, char**)
{
    using namespace smart_cast_tests;

    std::vector<std::thread> threads;
    for (int thread = 0; thread != 4; ++thread)
        threads.emplace_back(check_all);
    for (std::thread& thread : threads)
        thread.join();

    Weapon weapon;
    Object& object = weapon;
    require(&smart_cast<Item&>(object) == &weapon, "a cast of a reference");
    bool refused = false;
    try
    {
        (void)smart_cast<Sound&>(object);
    }
    catch (const std::bad_cast&)
    {
        refused = true;
    }
    require(refused, "a wrong cast of a reference does not fail");
    std::puts("PASS");
    return 0;
}
