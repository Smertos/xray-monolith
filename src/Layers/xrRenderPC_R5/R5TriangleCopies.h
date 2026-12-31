#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

namespace xray::render::r5
{
// The leaves of the game have each triangle twice, in the same place but wound the
// other way, because the camera culls back faces. A shadow map needs only one of them,
// and so does the camera where the copies differ only in what fits into one vertex.

// Numbers the triangles by their corners. The two windings of a triangle get an even
// number and the next odd one. Vertices with the same number in "places" are the same.
// Returns nothing if an index is outside of "places", or if the last triangle is not whole.
inline std::vector<std::uint32_t> r5_triangle_sides(
    std::span<const std::uint16_t> indices, std::span<const std::uint32_t> places)
{
    if (indices.size() % 3 != 0)
        return {};
    std::vector<std::array<std::uint32_t, 3>> corners(indices.size() / 3);
    std::vector<std::uint32_t> sides(corners.size());
    for (std::size_t triangle = 0; triangle != corners.size(); ++triangle)
    {
        for (std::size_t corner = 0; corner != 3; ++corner)
        {
            const std::uint16_t vertex = indices[3 * triangle + corner];
            if (vertex >= places.size())
                return {};
            corners[triangle][corner] = places[vertex];
        }
        // Each exchange of two corners turns the triangle around.
        for (const auto& [left, right] : {std::pair(0, 1), std::pair(1, 2), std::pair(0, 1)})
        {
            if (corners[triangle][left] > corners[triangle][right])
            {
                std::swap(corners[triangle][left], corners[triangle][right]);
                sides[triangle] ^= 1;
            }
        }
    }
    std::vector<std::uint32_t> order(corners.size());
    std::iota(order.begin(), order.end(), 0u);
    std::ranges::sort(order, {}, [&](std::uint32_t triangle) { return corners[triangle]; });
    std::uint32_t place = 0;
    for (std::size_t index = 0; index != order.size(); ++index)
    {
        if (index != 0 && corners[order[index]] != corners[order[index - 1]])
            place += 2;
        sides[order[index]] += place;
    }
    return sides;
}

// Two triangles of a list. The first one stays, and the other one is its copy.
struct R5TrianglePair
{
    std::uint32_t kept = 0;
    std::uint32_t copy = 0;
    bool operator==(const R5TrianglePair&) const = default;
};

// Finds the partner of each triangle, given their sides. The one that comes first in the
// list stays, and the pairs have the order of those. Finds nothing if a triangle has no
// partner.
inline std::vector<R5TrianglePair> r5_triangle_pairs(std::span<const std::uint32_t> sides)
{
    constexpr std::uint32_t None = std::numeric_limits<std::uint32_t>::max();
    if (sides.empty() || sides.size() % 2 != 0)
        return {};
    // For each side, the triangles that wait for a partner, the first one first.
    std::vector<std::uint32_t> first(std::ranges::max(sides) + 2, None), last(first.size(), None);
    std::vector<std::uint32_t> next(sides.size(), None), partner(sides.size(), None);
    std::size_t waiting = 0;
    for (std::uint32_t triangle = 0; triangle != sides.size(); ++triangle)
    {
        const std::uint32_t side = sides[triangle];
        if (std::uint32_t& other = first[side ^ 1]; other != None)
        {
            partner[other] = triangle;
            other = next[other];
            --waiting;
            continue;
        }
        if (first[side] == None)
            first[side] = triangle;
        else
            next[last[side]] = triangle;
        last[side] = triangle;
        ++waiting;
    }
    std::vector<R5TrianglePair> pairs;
    for (std::uint32_t triangle = 0; triangle != sides.size() && waiting == 0; ++triangle)
    {
        if (partner[triangle] != None)
            pairs.push_back({triangle, partner[triangle]});
    }
    return pairs;
}

// Moves the copies behind all triangles that stay.
inline void r5_put_copies_last(std::span<std::uint16_t> indices, std::span<const R5TrianglePair> pairs)
{
    const std::vector<std::uint16_t> source(indices.begin(), indices.end());
    const std::size_t half = indices.size() / 2;
    for (std::size_t pair = 0; pair != pairs.size(); ++pair)
    {
        std::copy_n(source.begin() + 3 * pairs[pair].kept, 3, indices.begin() + 3 * pair);
        std::copy_n(source.begin() + 3 * pairs[pair].copy, 3, indices.begin() + half + 3 * pair);
    }
}

inline constexpr std::uint16_t R5NoBackLight = 256;

// The copies of a leaf in the wind differ only in the baked light of their vertices. Gives
// each vertex that stays the light of its partner. Changes nothing and returns false if a
// vertex would need two values.
inline bool r5_find_back_light(std::span<const std::uint16_t> indices,
    std::span<const R5TrianglePair> pairs, std::span<const std::uint32_t> places,
    std::span<const std::uint8_t> light, std::span<std::uint16_t> back_light)
{
    std::vector<std::uint16_t> found(back_light.begin(), back_light.end());
    for (const R5TrianglePair& pair : pairs)
    {
        const auto front = indices.subspan(3 * std::size_t{pair.kept}, 3);
        const auto back = indices.subspan(3 * std::size_t{pair.copy}, 3);
        const auto place = [&](std::uint16_t vertex) { return places[vertex]; };
        for (const std::uint16_t vertex : front)
        {
            // A triangle with two corners in one place has no pixels.
            if (std::ranges::count(front, places[vertex], place) != 1)
                continue;
            const std::uint16_t value = light[*std::ranges::find(back, places[vertex], place)];
            if (found[vertex] != R5NoBackLight && found[vertex] != value)
                return false;
            found[vertex] = value;
        }
    }
    std::ranges::copy(found, back_light.begin());
    return true;
}

// The part of a list of triangles that a detail level uses.
struct R5DetailLevel
{
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    bool operator==(const R5DetailLevel&) const = default;
};

struct R5SingleTriangles
{
    std::vector<std::uint16_t> indices;
    // Without triangles for a level that must keep its copies.
    std::vector<R5DetailLevel> levels;
};

// The detail levels of a tree use overlapping parts of one list. This drops the copies from
// the list, so that each level still has its part. "accept" can refuse the pairs of a level.
template <typename Accept>
R5SingleTriangles r5_drop_copies(std::span<const std::uint16_t> indices,
    std::span<const R5DetailLevel> levels, std::span<const std::uint32_t> places, Accept&& accept)
{
    const std::vector<std::uint32_t> sides = r5_triangle_sides(indices, places);
    enum class Choice : std::uint8_t { None, Kept, Dropped };
    std::vector<Choice> choices(sides.size(), Choice::None);
    R5SingleTriangles result;
    result.levels.resize(levels.size());
    for (std::size_t level = 0; level != levels.size(); ++level)
    {
        const auto [first, count] = levels[level];
        if (first > sides.size() || count > sides.size() - first)
            continue;
        std::vector<R5TrianglePair> pairs = r5_triangle_pairs(std::span(sides).subspan(first, count));
        // An earlier level can have chosen which one of them stays.
        bool fits = !pairs.empty();
        for (R5TrianglePair& pair : pairs)
        {
            pair.kept += first;
            pair.copy += first;
            if (choices[pair.kept] == Choice::Dropped || choices[pair.copy] == Choice::Kept)
                std::swap(pair.kept, pair.copy);
            fits &= choices[pair.kept] != Choice::Dropped && choices[pair.copy] != Choice::Kept;
        }
        if (!fits || !accept(std::span<const R5TrianglePair>(pairs)))
            continue;
        for (const R5TrianglePair& pair : pairs)
        {
            choices[pair.kept] = Choice::Kept;
            choices[pair.copy] = Choice::Dropped;
        }
        result.levels[level].count = static_cast<std::uint32_t>(pairs.size());
    }
    // How many triangles stay before each one.
    std::vector<std::uint32_t> before(sides.size() + 1);
    for (std::size_t triangle = 0; triangle != sides.size(); ++triangle)
    {
        before[triangle + 1] = before[triangle] + (choices[triangle] == Choice::Kept ? 1 : 0);
        if (choices[triangle] == Choice::Kept)
            result.indices.insert(result.indices.end(),
                indices.begin() + 3 * triangle, indices.begin() + 3 * triangle + 3);
    }
    for (std::size_t level = 0; level != levels.size(); ++level)
    {
        if (result.levels[level].count != 0)
            result.levels[level].first = before[levels[level].first];
    }
    return result;
}
} // namespace xray::render::r5
