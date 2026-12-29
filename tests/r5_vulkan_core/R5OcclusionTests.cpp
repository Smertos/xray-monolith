#include "R5Occlusion.h"

#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <optional>
#include <random>

namespace r5_occlusion_tests
{
using namespace xray::render::r5;
using Point = R5Occlusion::Point;
using Triangle = R5Occlusion::Triangle;

// A camera at a height of 2 that looks along +z, with 90 degrees to each side.
constexpr Point Camera = {0.f, 2.f, 0.f};
constexpr float Near = .1f;

std::array<float, 16> view_projection()
{
    constexpr float Far = 500.f;
    constexpr float Depth = Far / (Far - Near);
    return {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, Depth, 1.f,
        0.f, -Camera[1], -Near * Depth, 0.f};
}

// Faces the camera.
void add_wall(std::vector<Triangle>& triangles, float left, float right, float bottom,
    float top, float z, bool two_sided = false)
{
    const Point a = {left, bottom, z}, b = {right, bottom, z}, c = {left, top, z}, d = {right, top, z};
    triangles.push_back({{a, c, b}, two_sided});
    triangles.push_back({{c, d, b}, two_sided});
}

bool ray_hits(const Triangle& triangle, const Point& target)
{
    const auto sub = [](const Point& a, const Point& b) {
        return std::array<double, 3>{double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]};
    };
    const auto cross = [](const auto& a, const auto& b) {
        return std::array<double, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]};
    };
    const auto dot = [](const auto& a, const auto& b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    };
    const auto direction = sub(target, Camera);
    const auto u = sub(triangle.corners[1], triangle.corners[0]);
    const auto v = sub(triangle.corners[2], triangle.corners[0]);
    const auto normal = cross(u, v);
    const auto offset = sub(Camera, triangle.corners[0]);
    if (!triangle.two_sided && dot(normal, offset) <= 0.)
        return false;
    const auto p = cross(direction, v);
    const double determinant = dot(u, p);
    if (std::abs(determinant) < 1e-12)
        return false;
    const double first = dot(offset, p) / determinant;
    const auto q = cross(offset, u);
    const double second = dot(direction, q) / determinant;
    const double distance = dot(v, q) / determinant;
    return first >= 0. && second >= 0. && first + second <= 1. && distance > 0. && distance < 1.;
}

// What a ray from the camera reaches must not count as hidden. The occluders have no pixel
// for a slit between them that is thinner than one, so only those may be lost.
void nothing_visible_is_hidden()
{
    std::mt19937 random(7);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    int hidden = 0;
    int seen = 0;
    int slits = 0;
    for (int scene = 0; scene != 200; ++scene)
    {
        std::vector<Triangle> triangles;
        for (int index = 0; index != 12; ++index)
        {
            const Point center = {between(-30.f, 30.f), between(-5.f, 15.f), between(-2.f, 60.f)};
            Triangle& triangle = triangles.emplace_back();
            triangle.two_sided = index % 2 == 0;
            for (Point& corner : triangle.corners)
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    corner[axis] = center[axis] + between(-25.f, 25.f);
            }
        }
        R5Occlusion occlusion;
        occlusion.load(triangles);
        occlusion.draw(view_projection(), Camera, Near);
        for (int box = 0; box != 400; ++box)
        {
            Point low;
            Point high;
            const Point center = {between(-60.f, 60.f), between(-30.f, 40.f), between(1.f, 120.f)};
            const float size = between(.05f, 4.f);
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                low[axis] = center[axis] - size;
                high[axis] = center[axis] + size;
            }
            if (occlusion.box_visible(low, high))
            {
                ++seen;
                continue;
            }
            ++hidden;
            for (int sample = 0; sample != 40; ++sample)
            {
                const Point target = {between(low[0], high[0]), between(low[1], high[1]),
                    between(low[2], high[2])};
                const float z = target[2];
                if (z <= Near || std::abs(target[0]) > z || std::abs(target[1] - Camera[1]) > z)
                    continue;
                const auto blocked = [&](float right, float up) {
                    const Point beside = {target[0] + right * z * 2.f / R5Occlusion::Width,
                        target[1] + up * z * 2.f / R5Occlusion::Height, z};
                    return std::ranges::any_of(triangles,
                        [&](const Triangle& triangle) { return ray_hits(triangle, beside); });
                };
                if (blocked(0.f, 0.f))
                    continue;
                assert((blocked(-1.f, 0.f) && blocked(1.f, 0.f)) ||
                    (blocked(0.f, -1.f) && blocked(0.f, 1.f)) ||
                    (blocked(-1.f, -1.f) && blocked(1.f, 1.f)) ||
                    (blocked(-1.f, 1.f) && blocked(1.f, -1.f)));
                ++slits;
                break;
            }
        }
    }
    std::printf("random boxes: %d hidden, %d seen, %d behind a slit\n", hidden, seen, slits);
    assert(hidden > 500 && seen > 500 && slits * 500 < hidden);
}
} // namespace r5_occlusion_tests

int R5OcclusionTests(int, char**)
{
    using namespace r5_occlusion_tests;
    R5Occlusion occlusion;
    const auto sees = [&](Point low, Point high) { return occlusion.box_visible(low, high); };

    // Without occluders, all is visible.
    occlusion.load({});
    occlusion.draw(view_projection(), Camera, Near);
    assert(sees({-1.f, 0.f, 50.f}, {1.f, 1.f, 51.f}));

    std::vector<Triangle> triangles;
    add_wall(triangles, -10.f, 0.f, 0.f, 8.f, 10.f);
    add_wall(triangles, 0.f, 5.f, 0.f, 8.f, 10.f);
    // Not a triangle.
    triangles.push_back({{Point{1.f, 1.f, 1.f}, Point{1.f, 1.f, 1.f}, Point{2.f, 1.f, 1.f}}, true});
    occlusion.load(triangles);
    assert(sees({-1.f, 1.f, 50.f}, {1.f, 2.f, 51.f}));
    occlusion.draw(view_projection(), Camera, Near);
    // Also across the edge between two triangles.
    assert(!sees({-1.f, 2.5f, 50.f}, {1.f, 6.f, 51.f}));
    assert(!occlusion.sphere_visible({0.f, 4.f, 30.f}, 2.f));
    // Before the wall, through it, above it, beside it, and around the camera.
    assert(sees({-1.f, 1.f, 8.f}, {1.f, 2.f, 9.f}));
    assert(sees({-1.f, 1.f, 9.f}, {1.f, 2.f, 11.f}));
    assert(sees({-1.f, 2.5f, 50.f}, {1.f, 60.f, 51.f}));
    assert(sees({24.f, 3.f, 50.f}, {30.f, 4.f, 51.f}) && !sees({20.f, 3.f, 50.f}, {23.f, 4.f, 51.f}));
    assert(sees({-1.f, 1.f, -1.f}, {1.f, 3.f, 1.f}));
    // The wall itself, and what is flush with it.
    assert(sees({-10.f, 0.f, 10.f}, {5.f, 8.f, 10.f}));
    assert(sees({-1.f, 2.f, 10.4f}, {1.f, 3.f, 10.5f}) && !sees({-1.f, 2.f, 10.7f}, {1.f, 3.f, 10.8f}));
    // A part of a portal.
    const std::array<Point, 3> behind = {{{-1.f, 3.f, 20.f}, {1.f, 3.f, 20.f}, {0.f, 5.f, 20.f}}};
    const std::array<Point, 3> above = {{{-1.f, 3.f, 20.f}, {1.f, 3.f, 20.f}, {0.f, 25.f, 20.f}}};
    assert(!occlusion.visible(behind) && occlusion.visible(above));

    // A box that begins behind the camera and passes beside the wall.
    triangles.clear();
    add_wall(triangles, -40.f, 3.f, -10.f, 40.f, 5.f);
    occlusion.load(triangles);
    occlusion.draw(view_projection(), Camera, Near);
    assert(sees({4.f, 2.f, -1.f}, {5.f, 3.f, 20.f}));

    // The nearer one of two walls counts, in any order.
    for (const bool near_first : {false, true})
    {
        triangles.clear();
        for (const bool near_wall : {near_first, !near_first})
            add_wall(triangles, -40.f, 40.f, -10.f, 40.f, near_wall ? 10.f : 30.f);
        occlusion.load(triangles);
        occlusion.draw(view_projection(), Camera, Near);
        assert(!sees({-1.f, 2.5f, 20.f}, {1.f, 6.f, 21.f}));
    }

    // A gap of a tenth of a metre in ten metres lets something through.
    triangles.clear();
    add_wall(triangles, -10.f, -.05f, 0.f, 8.f, 10.f);
    add_wall(triangles, .05f, 10.f, 0.f, 8.f, 10.f);
    occlusion.load(triangles);
    occlusion.draw(view_projection(), Camera, Near);
    assert(sees({-1.f, 2.5f, 50.f}, {1.f, 6.f, 51.f}));
    assert(!sees({5.f, 2.5f, 50.f}, {7.f, 6.f, 51.f}));

    // The back of a wall hides something only if both sides count.
    for (const bool two_sided : {false, true})
    {
        triangles.clear();
        add_wall(triangles, 10.f, -10.f, 0.f, 8.f, 10.f, two_sided);
        occlusion.load(triangles);
        occlusion.draw(view_projection(), Camera, Near);
        assert(sees({-1.f, 2.5f, 50.f}, {1.f, 6.f, 51.f}) != two_sided);
    }

    // The near plane cuts a floor below the camera. It hides the cellar.
    triangles = {{{Point{-300.f, 0.f, -300.f}, Point{-300.f, 0.f, 300.f}, Point{300.f, 0.f, 300.f}}},
        {{Point{-300.f, 0.f, -300.f}, Point{300.f, 0.f, 300.f}, Point{300.f, 0.f, -300.f}}}};
    occlusion.load(triangles);
    occlusion.draw(view_projection(), Camera, Near);
    assert(!sees({-3.f, -5.f, 5.f}, {3.f, -1.f, 6.f}));
    assert(sees({-3.f, .1f, 5.f}, {3.f, 1.f, 6.f}));

    occlusion.clear();
    assert(sees({-3.f, -5.f, 5.f}, {3.f, -1.f, 6.f}));
    nothing_visible_is_hidden();
    return 0;
}
