#include "R5GeometryOptimization.h"

#include <cstdlib>
#include <iostream>

namespace r5_geometry_optimization_tests
{
using namespace xray::render::r5;

struct Case
{
    const char* name;
    R5GeometryOptimization settings;
    R5OptimizedGeometry geometry;
    // The last distance in meters at which R4 still draws it, or 0 for no end.
    float last_distance;
    bool for_shadows = false;
};

// From the tables in r__dsgraph_build.cpp.
constexpr Case Cases[] = {
    {"a crate, off", {.static_level = 0}, {.volume = 20, .is_static = true}, 0},
    {"a crate, low", {.static_level = 1}, {.volume = 20, .is_static = true}, 200},
    {"a crate, medium", {.static_level = 2}, {.volume = 20, .is_static = true}, 50},
    {"a crate, high", {.static_level = 3}, {.volume = 20, .is_static = true}, 50},
    {"a crate, ultra", {.static_level = 4}, {.volume = 20, .is_static = true}, 35},
    {"a house, medium", {.static_level = 2}, {.volume = 6000, .is_static = true}, 400},
    {"a house, high", {.static_level = 3}, {.volume = 6000, .is_static = true}, 350},
    {"a hill, ultra", {.static_level = 4}, {.volume = 30000, .is_static = true}, 0},
    {"a tree, ultra", {.static_level = 4},
        {.volume = 20, .is_static = true, .keeps_its_distance = true}, 0},
    {"a bottle, off", {.dynamic_level = 0}, {.volume = .5f}, 0},
    {"a bottle, low", {.dynamic_level = 1}, {.volume = .5f}, 80},
    {"a bottle, medium", {.dynamic_level = 2}, {.volume = .5f}, 40},
    {"a bottle, high", {.dynamic_level = 3}, {.volume = .5f}, 30},
    {"a stalker, low", {.dynamic_level = 1}, {.volume = 5}, 250},
    {"a stalker, medium", {.dynamic_level = 2}, {.volume = 5}, 200},
    {"a stalker, ultra", {.dynamic_level = 4}, {.volume = 5}, 50},
    // Shadows use the third static table, for objects as well.
    {"the shadow of a stalker", {}, {.volume = 5}, 50, true},
    {"the shadow of a tree", {},
        {.volume = 300, .is_static = true, .keeps_its_distance = true}, 150, true},
    {"the shadow of a house", {}, {.volume = 6000, .is_static = true}, 160, true},
    {"the shadow of a hill", {}, {.volume = 60000, .is_static = true}, 0, true},
    {"the shadow of a stalker, not optimized", {.shadows = false},
        {.volume = 5}, 200, true},
    {"the shadow of a crate, off", {.static_level = 0},
        {.volume = 20, .is_static = true}, 0, true},
};
} // namespace r5_geometry_optimization_tests

int R5GeometryOptimizationTests(int, char**)
{
    using namespace r5_geometry_optimization_tests;
    for (const Case& test : Cases)
    {
        R5OptimizedGeometry geometry = test.geometry;
        const bool endless = test.last_distance == 0;
        geometry.distance = endless ? 5000 : test.last_distance;
        const bool near = r5_is_valuable(test.settings, geometry, test.for_shadows);
        geometry.distance += .1f;
        const bool far = r5_is_valuable(test.settings, geometry, test.for_shadows);
        if (!near || far != endless)
        {
            std::cerr << "FAIL: " << test.name << " ends at the wrong distance\n";
            return EXIT_FAILURE;
        }
    }
    // A small object can be out of sight and still cast its shadow, and the reverse.
    const R5GeometryUse bottle = r5_geometry_use({}, {.volume = .5f, .distance = 45});
    const R5GeometryUse stalker = r5_geometry_use({}, {.volume = 5, .distance = 100});
    const R5GeometryUse tree = r5_geometry_use(
        {}, {.volume = 300, .distance = 200, .is_static = true, .keeps_its_distance = true});
    if (bottle != R5GeometryUse{false, true} || stalker != R5GeometryUse{true, false} ||
        tree != R5GeometryUse{true, false})
    {
        std::cerr << "FAIL: camera and shadows do not have their own distances\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
