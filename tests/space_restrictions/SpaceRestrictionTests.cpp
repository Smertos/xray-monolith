#include "StdAfx.h"

#include "space_restriction_base.h"
#include "space_restriction_bridge.h"
#include "space_restriction_composition.h"
#include "space_restriction_manager.h"

#include <cstdio>
#include <cstdlib>

namespace space_restriction_tests
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// Stands for the shape of a restrictor, without a level graph.
class ReadyRestriction final : public CSpaceRestrictionBase
{
public:
    explicit ReadyRestriction(shared_str name) : m_name(name) { m_initialized = true; }
    void initialize() override {}
    bool inside(const Fsphere&) override { return false; }
    bool shape() const override { return true; }
    bool default_restrictor() const override { return false; }
    Fsphere sphere() const override
    {
        Fsphere sphere;
        sphere.P.set(0.f, 0.f, 0.f);
        sphere.R = 1.f;
        return sphere;
    }
    shared_str name() const override { return m_name; }

private:
    shared_str m_name;
};

// Leaving a level frees all restrictions at once. A composition such as "a,b"
// still counts references to "a" and "b", which come first in the map.
void clearing_frees_compositions_before_their_parts()
{
    CSpaceRestrictionManager manager;
    for (int level = 0; level != 3; ++level)
    {
        string64 names[40];
        for (int index = 0; index != 40; ++index)
        {
            xr_sprintf(names[index], "zone_%02d", index);
            manager.restriction(names[index])->change_implementation(
                xr_new<ReadyRestriction>(shared_str(names[index])));
        }
        for (int index = 0; index != 39; ++index)
        {
            string256 pair;
            strconcat(sizeof(pair), pair, names[index], ",", names[index + 1]);
            const auto composition = manager.restriction(pair);
            composition->initialize();
            require(composition->initialized(), "the composition was not built");
        }
        require(g_restriction_checker == 39, "unexpected number of compositions");
        manager.clear();
        require(g_restriction_checker == 0, "a composition was not destroyed");

        // Walks the freed blocks, which aborts if one was written to.
        void* blocks[256];
        for (void*& block : blocks)
            block = xr_malloc(24);
        for (void*& block : blocks)
            xr_free(block);
    }
}

// A level or a mod can define any number of them. The list used to end at 128
// names on the stack and at 4096 characters.
void long_lists_keep_every_name()
{
    CSpaceRestrictionManager manager;
    xr_string sorted;
    xr_string reversed;
    for (int index = 0; index != 1000; ++index)
    {
        string64 name;
        xr_sprintf(name, "a_restrictor_with_a_long_name_%04d", index);
        sorted += (index ? "," : "") + xr_string(name);
        xr_sprintf(name, "a_restrictor_with_a_long_name_%04d", 999 - index);
        reversed += (index ? "," : "") + xr_string(name);
    }
    require(manager.restriction(reversed.c_str())->name() == shared_str(sorted.c_str()),
        "a long list lost names or was not sorted");

    const ALife::_OBJECT_ID object = 1;
    manager.restrict(object, sorted.c_str(), "");
    require(manager.out_restrictions(object) == shared_str(sorted.c_str()),
        "an object lost restrictions");
    manager.add_restrictions(object, "b_added", "");
    require(manager.out_restrictions(object) == shared_str((sorted + ",b_added").c_str()),
        "a restriction was not added to a long list");
    manager.remove_restrictions(object, sorted.c_str(), "");
    require(manager.out_restrictions(object) == shared_str("b_added"),
        "a long list was not removed");
}
} // namespace space_restriction_tests

int SpaceRestrictionTests(int, char**)
{
    using namespace space_restriction_tests;

    Core._initialize("space_restrictions", nullptr, FALSE);
    clearing_frees_compositions_before_their_parts();
    long_lists_keep_every_name();
    std::puts("space restrictions: ok");
    std::fflush(stdout);
    // The engine globals are not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
