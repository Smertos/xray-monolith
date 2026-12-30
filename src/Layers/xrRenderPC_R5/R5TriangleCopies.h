#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace xray::render::r5
{
// The leaves of the game have each triangle twice, in the same place but wound the
// other way, because the camera culls back faces. A shadow map needs only one of
// them. Reorders the indices so that the first half has one triangle of each pair,
// and the second half the other ones. Changes nothing and returns false if a
// triangle has no partner. Vertices with the same number in "places" are the same
// for a shadow.
inline bool r5_split_triangle_copies(
    std::span<std::uint16_t> indices, std::span<const std::uint32_t> places)
{
    struct Triangle
    {
        std::array<std::uint32_t, 3> corners;
        bool reversed = false;
        std::size_t first_index = 0;
    };
    if (indices.empty() || indices.size() % 6 != 0)
        return false;
    std::vector<Triangle> triangles;
    triangles.reserve(indices.size() / 3);
    for (std::size_t first = 0; first != indices.size(); first += 3)
    {
        Triangle triangle = {{}, false, first};
        for (std::size_t corner = 0; corner != 3; ++corner)
        {
            if (indices[first + corner] >= places.size())
                return false;
            triangle.corners[corner] = places[indices[first + corner]];
        }
        // Each exchange of two corners turns the triangle around.
        for (const auto& [left, right] : {std::pair(0, 1), std::pair(1, 2), std::pair(0, 1)})
        {
            if (triangle.corners[left] > triangle.corners[right])
            {
                std::swap(triangle.corners[left], triangle.corners[right]);
                triangle.reversed = !triangle.reversed;
            }
        }
        triangles.push_back(triangle);
    }
    std::ranges::sort(triangles, {}, [](const Triangle& triangle)
        { return std::tie(triangle.corners, triangle.reversed, triangle.first_index); });

    // The first indices of both triangles, the one that came first in the front.
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    pairs.reserve(triangles.size() / 2);
    for (auto group = triangles.begin(); group != triangles.end();)
    {
        const auto end = std::find_if(group, triangles.end(),
            [&](const Triangle& triangle) { return triangle.corners != group->corners; });
        const auto reversed = std::find_if(group, end, [](const Triangle& triangle) { return triangle.reversed; });
        if (reversed - group != end - reversed)
            return false;
        for (auto front = group, back = reversed; back != end; ++front, ++back)
            pairs.push_back(std::minmax(front->first_index, back->first_index));
        group = end;
    }
    std::ranges::sort(pairs);

    const std::vector<std::uint16_t> source(indices.begin(), indices.end());
    const std::size_t half = indices.size() / 2;
    for (std::size_t pair = 0; pair != pairs.size(); ++pair)
    {
        std::copy_n(source.begin() + pairs[pair].first, 3, indices.begin() + 3 * pair);
        std::copy_n(source.begin() + pairs[pair].second, 3, indices.begin() + half + 3 * pair);
    }
    return true;
}
} // namespace xray::render::r5
