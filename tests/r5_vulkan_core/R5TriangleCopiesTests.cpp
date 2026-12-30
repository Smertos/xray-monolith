#include "R5TriangleCopies.h"

#include <array>
#include <cstdlib>
#include <iostream>

namespace r5_triangle_copies_tests
{
using xray::render::r5::r5_split_triangle_copies;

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

void the_first_half_has_one_of_each_pair()
{
    // Two triangles, then their partners in another order and from another corner.
    std::array<std::uint16_t, 12> leaf = {0, 1, 2, 2, 1, 3, 7, 5, 6, 6, 5, 4};
    require(r5_split_triangle_copies(leaf, places), "a leaf with two sides was not found");
    require(leaf == std::array<std::uint16_t, 12>{0, 1, 2, 2, 1, 3, 6, 5, 4, 7, 5, 6},
        "the triangles have a wrong order");

    // The partner can come first, and a leaf can be there twice.
    std::array<std::uint16_t, 12> mixed = {2, 1, 0, 6, 5, 4, 4, 5, 6, 0, 1, 2};
    require(r5_split_triangle_copies(mixed, places), "four sides in one place are two pairs");
    require(mixed == std::array<std::uint16_t, 12>{2, 1, 0, 6, 5, 4, 4, 5, 6, 0, 1, 2},
        "an order that was right has changed");
}

void a_side_without_a_partner_keeps_the_mesh()
{
    const auto refused = [](auto indices, std::span<const std::uint32_t> vertices, const char* message) {
        const auto before = indices;
        require(!r5_split_triangle_copies(indices, vertices) && indices == before, message);
    };
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 4, 5, 6}, places, "two triangles with one side are a pair");
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 7, 5, 4}, places, "triangles in two places are a pair");
    refused(std::array<std::uint16_t, 9>{0, 1, 2, 6, 5, 4, 1, 2, 3}, places, "a triangle too many was ignored");
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 9, 5, 4}, places, "a vertex outside the mesh was read");
    refused(std::array<std::uint16_t, 0>{}, places, "a mesh without triangles has copies");
    // The texture or the stiffness of one corner differs.
    constexpr std::array<std::uint32_t, 8> other = {0, 1, 2, 3, 0, 1, 4, 3};
    refused(std::array<std::uint16_t, 6>{0, 1, 2, 6, 5, 4}, other, "a partner that looks different was accepted");
}
} // namespace r5_triangle_copies_tests

int R5TriangleCopiesTests(int, char**)
{
    using namespace r5_triangle_copies_tests;

    the_first_half_has_one_of_each_pair();
    a_side_without_a_partner_keeps_the_mesh();
    return EXIT_SUCCESS;
}
