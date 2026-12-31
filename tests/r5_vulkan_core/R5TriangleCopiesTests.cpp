#include "R5TriangleCopies.h"

#include <array>
#include <cstdlib>
#include <iostream>

namespace r5_triangle_copies_tests
{
using namespace xray::render::r5;

void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

// Vertices 4 to 7 are in the same places as 0 to 3, with other normals.
constexpr std::array<std::uint32_t, 8> places = {0, 1, 2, 3, 0, 1, 2, 3};

std::vector<R5TrianglePair> pairs_of(
    std::span<const std::uint16_t> indices, std::span<const std::uint32_t> vertices = places)
{
    return r5_triangle_pairs(r5_triangle_sides(indices, vertices));
}

void the_first_half_has_one_of_each_pair()
{
    // Two triangles, then their partners in another order and from another corner.
    std::array<std::uint16_t, 12> leaf = {0, 1, 2, 2, 1, 3, 7, 5, 6, 6, 5, 4};
    const auto pairs = pairs_of(leaf);
    require(pairs == std::vector<R5TrianglePair>{{0, 3}, {1, 2}}, "a leaf with two sides was not found");
    r5_put_copies_last(leaf, pairs);
    require(leaf == std::array<std::uint16_t, 12>{0, 1, 2, 2, 1, 3, 6, 5, 4, 7, 5, 6},
        "the triangles have a wrong order");

    // The partner can come first, and a leaf can be there twice.
    constexpr std::array<std::uint16_t, 12> mixed = {2, 1, 0, 6, 5, 4, 4, 5, 6, 0, 1, 2};
    require(pairs_of(mixed) == std::vector<R5TrianglePair>{{0, 2}, {1, 3}}, "four sides in one place are two pairs");
}

void a_side_without_a_partner_has_no_pairs()
{
    const auto refused = [](const auto& indices, std::span<const std::uint32_t> vertices, const char* message) {
        require(pairs_of(indices, vertices).empty(), message);
    };
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 4, 5, 6}, places, "two triangles with one side are a pair");
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 7, 5, 4}, places, "triangles in two places are a pair");
    refused(std::array<std::uint16_t, 9>{0, 1, 2, 6, 5, 4, 1, 2, 3}, places, "a triangle too many was ignored");
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 9, 5, 4}, places, "a vertex outside the mesh was read");
    refused(std::array<std::uint16_t, 0>{}, places, "a mesh without triangles has copies");
    // Two whole triangles, which are a pair, and a part of a third one.
    refused(std::array<std::uint16_t, 7>{0, 1, 2, 6, 5, 4, 0}, places, "one index too many was ignored");
    refused(std::array<std::uint16_t, 8>{0, 1, 2, 6, 5, 4, 0, 1}, places, "two indices too many were ignored");
    // The texture or the stiffness of one corner differs.
    constexpr std::array<std::uint32_t, 8> other = {0, 1, 2, 3, 0, 1, 4, 3};
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 6, 5, 4}, other, "a partner that looks different was accepted");
}

constexpr std::array<std::uint8_t, 8> light = {10, 11, 12, 13, 20, 21, 22, 23};

void a_vertex_gets_the_light_of_its_partner()
{
    constexpr std::uint16_t None = R5NoBackLight;
    std::array<std::uint16_t, 8> back;
    back.fill(None);
    const auto find = [&](const auto& indices) {
        return r5_find_back_light(indices, pairs_of(indices), places, light, back); };
    require(find(std::array<std::uint16_t, 12>{0, 1, 2, 2, 1, 3, 6, 5, 4, 7, 5, 6}) &&
            back == std::array<std::uint16_t, 8>{20, 21, 22, 23, None, None, None, None},
        "a vertex has the wrong light on its back");
    // Another mesh with these vertices, the other way round.
    require(find(std::array<std::uint16_t, 6>{6, 5, 4, 0, 1, 2}) && back[4] == 10 && back[6] == 12 && back[0] == 20,
        "the second mesh has the wrong light");

    // The same front for two backs, in two meshes and in one.
    const auto refused = [&](const auto& indices, const char* message) {
        const auto before = back;
        require(!find(indices) && back == before, message);
    };
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 2, 1, 0}, "a vertex changed its light");
    back.fill(None);
    refused(std::array<std::uint16_t, 12>{0, 1, 2, 0, 1, 2, 6, 5, 4, 2, 1, 0}, "a vertex has two lights");
    // Two corners in one place have no pixel, so their light does not matter.
    require(find(std::array<std::uint16_t, 6>{0, 4, 1, 5, 0, 4}), "a triangle without an area was refused");
}

void detail_levels_keep_their_parts()
{
    // A leaf, its copy, the same for a second leaf, and a simpler second leaf with its copy.
    constexpr std::array<std::uint16_t, 18> list = {
        2, 1, 3, 7, 5, 6, 0, 1, 2, 6, 5, 4, 0, 1, 3, 7, 5, 4};
    // Both leaves, then one with only one simpler copy, then the simpler one.
    constexpr std::array<R5DetailLevel, 4> levels = {{{0, 4}, {1, 4}, {2, 4}, {4, 9}}};
    std::array<std::uint16_t, 8> back;
    back.fill(R5NoBackLight);
    const auto accept = [&](std::span<const R5TrianglePair> pairs) {
        return r5_find_back_light(list, pairs, places, light, back); };
    const R5SingleTriangles single = r5_drop_copies(list, levels, places, accept);
    require(single.indices == std::vector<std::uint16_t>{2, 1, 3, 0, 1, 2, 0, 1, 3}, "a copy is left");
    require(single.levels == std::vector<R5DetailLevel>{{0, 2}, {0, 0}, {1, 2}, {0, 0}},
        "a detail level has the wrong part");
    require(back[0] == 20 && back[3] == 23 && back[4] == R5NoBackLight, "a detail level has the wrong light");

    // The second level needs the copy that the first one dropped.
    constexpr std::array<std::uint16_t, 9> chain = {0, 1, 2, 6, 5, 4, 0, 1, 2};
    constexpr std::array<R5DetailLevel, 2> overlapping = {{{0, 2}, {1, 2}}};
    const auto all = [](auto) { return true; };
    const R5SingleTriangles shared = r5_drop_copies(chain, overlapping, places, all);
    require(shared.indices == std::vector<std::uint16_t>{0, 1, 2, 0, 1, 2} &&
            shared.levels == std::vector<R5DetailLevel>{{0, 1}, {1, 1}},
        "a level lost the triangle that another one dropped");
    const auto none = [](auto) { return false; };
    require(r5_drop_copies(chain, overlapping, places, none).indices.empty(), "refused pairs were used");
}
} // namespace r5_triangle_copies_tests

int R5TriangleCopiesTests(int, char**)
{
    using namespace r5_triangle_copies_tests;

    the_first_half_has_one_of_each_pair();
    a_side_without_a_partner_has_no_pairs();
    a_vertex_gets_the_light_of_its_partner();
    detail_levels_keep_their_parts();
    return EXIT_SUCCESS;
}
