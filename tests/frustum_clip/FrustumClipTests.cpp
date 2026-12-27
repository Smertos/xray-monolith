// The clipper decides on the sign bit of a float, which it reads through an
// integer pointer. With strict aliasing GCC returned random corners.
#include "stdafx.h"

#include "../../src/xrCDB/Frustum.h"

#include <cstdlib>
#include <iostream>
#include <string>

#include "../../src/xrGame/Actor_Flags.h"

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
void require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::cerr << "FAIL: " << message << std::endl;
    std::_Exit(EXIT_FAILURE);
}

// Keeps the points with -limit < x < limit and -limit < y < limit.
CFrustum square_frustum(float limit)
{
    const float normals[4][2] = {{1.f, 0.f}, {-1.f, 0.f}, {0.f, 1.f}, {0.f, -1.f}};
    Fplane planes[4];
    for (int index = 0; index != 4; ++index)
    {
        planes[index].n.set(normals[index][0], normals[index][1], 0.f);
        planes[index].d = -limit;
    }
    CFrustum frustum;
    frustum.CreateFromPlanes(planes, 4);
    return frustum;
}

sPoly regular_polygon(int corners)
{
    sPoly polygon;
    for (int index = 0; index != corners; ++index)
    {
        const float angle = PI_MUL_2 * index / corners;
        polygon.push_back(Fvector().set(_cos(angle), _sin(angle), 0.f));
    }
    return polygon;
}

void a_polygon_inside_keeps_all_corners(int corners)
{
    const std::string name = std::to_string(corners) + " corners: ";
    sPoly source = regular_polygon(corners);
    sPoly expected = source;
    sPoly buffer;
    const sPoly* result = square_frustum(2.f).ClipPoly(source, buffer);
    require(result && int(result->size()) == corners, name + "the number of corners changed");
    for (int index = 0; index != corners; ++index)
        require((*result)[index].similar(expected[index], EPS_S), name + "a corner moved");
}

void a_polygon_across_the_border_is_cut(int corners)
{
    const float limit = 0.5f;
    sPoly source = regular_polygon(corners);
    sPoly buffer;
    const sPoly* result = square_frustum(limit).ClipPoly(source, buffer);
    require(result && result->size() >= 4, "a polygon across the border disappeared");
    Fbox box;
    box.invalidate();
    for (const Fvector& corner : *result)
        box.modify(corner);
    require(fsimilar(box.min.x, -limit, EPS_L) && fsimilar(box.max.x, limit, EPS_L) &&
            fsimilar(box.min.y, -limit, EPS_L) && fsimilar(box.max.y, limit, EPS_L),
        "a polygon was not cut at the border");
}

void rounding_follows_new_values()
{
    float values[64];
    for (int round = 0; round != 100; ++round)
        for (int index = 0; index != 64; ++index)
        {
            values[index] = float(index - 32 + round) + 0.25f;
            require(iFloor(values[index]) == index - 32 + round, "iFloor used an old value");
            require(iCeil(values[index]) == index - 31 + round, "iCeil used an old value");
            require(!negative(values[index]) == (index - 32 + round >= 0), "a sign is wrong");
        }
}

// MSVC's rand() uses the same formula, so these numbers are well known.
void random_numbers_match_msvc()
{
    CRandom random(1);
    for (const int expected : {41, 18467, 6334, 26500, 19169, 15724, 11478, 29358})
        require(random.randI() == expected, "the random sequence differs from MSVC");
}
} // namespace

int main()
{
    Core._initialize("FrustumClipTests", nullptr, FALSE);
    for (int corners = 3; corners != 40; ++corners)
        a_polygon_inside_keeps_all_corners(corners);
    for (int corners = 8; corners != 32; ++corners)
        a_polygon_across_the_border_is_cut(corners);
    rounding_follows_new_values();
    random_numbers_match_msvc();
    std::cout << "frustum clip tests passed" << std::endl;
    // Engine teardown is not part of this test.
    std::_Exit(EXIT_SUCCESS);
}
