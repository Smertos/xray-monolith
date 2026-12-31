#include "R5Occlusion.h"

#undef NDEBUG
#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <optional>
#include <random>
#include <vector>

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

// Every pixel of every triangle, one after the other. It says what the fast way must draw.
std::vector<float> slow_picture(const std::vector<Triangle>& triangles,
    const std::array<float, 16>& matrix, const Point& camera, float near_plane)
{
    constexpr int Width = R5Occlusion::Width;
    constexpr int Height = R5Occlusion::Height;
    struct Vertex
    {
        float x, y, w;
    };
    struct Corner
    {
        double x, y, depth;
    };
    std::vector<float> picture(Width * Height);
    const auto draw = [&](const std::array<Vertex, 3>& corners) {
        std::array<Corner, 3> v;
        std::ranges::transform(corners, v.begin(), [](const Vertex& corner) {
            const double depth = 1. / corner.w;
            return Corner{(corner.x * depth * .5 + .5) * Width - .5,
                (.5 - corner.y * depth * .5) * Height - .5, depth};
        });
        double area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
        if (area < 0.)
        {
            std::swap(v[1], v[2]);
            area = -area;
        }
        if (!(area > 1e-9))
            return;
        const double du = ((v[1].depth - v[0].depth) * (v[2].y - v[0].y) -
            (v[2].depth - v[0].depth) * (v[1].y - v[0].y)) / area;
        const double dv = ((v[2].depth - v[0].depth) * (v[1].x - v[0].x) -
            (v[1].depth - v[0].depth) * (v[2].x - v[0].x)) / area;
        const double farthest = std::min({v[0].depth, v[1].depth, v[2].depth});
        for (int y = 0; y != Height; ++y)
        {
            double begin = std::ceil(std::max(std::min({v[0].x, v[1].x, v[2].x}), 0.));
            double end = std::floor(std::min(std::max({v[0].x, v[1].x, v[2].x}), Width - 1.));
            if (y < std::min({v[0].y, v[1].y, v[2].y}) ||
                y > std::max({v[0].y, v[1].y, v[2].y}))
                continue;
            for (std::size_t edge = 0; edge != 3; ++edge)
            {
                const Corner& a = v[edge];
                const Corner& b = v[(edge + 1) % 3];
                const double slope = a.y - b.y;
                const double value = (b.x - a.x) * (y - a.y) + slope * -a.x;
                if (slope > 0.)
                    begin = std::max(begin, std::ceil(-value / slope));
                else if (slope < 0.)
                    end = std::min(end, std::floor(-value / slope));
                else if (value < 0.)
                    end = -1.;
            }
            for (int x = 0; x != Width; ++x)
            {
                if (x < begin || x > end)
                    continue;
                const double depth = v[0].depth + du * (x - v[0].x) + dv * (y - v[0].y);
                float& pixel = picture[y * Width + x];
                pixel = std::max(pixel, static_cast<float>(std::max(
                    depth - .5 * (std::abs(du) + std::abs(dv)), farthest)));
            }
        }
    };
    for (const Triangle& triangle : triangles)
    {
        const auto& [a, b, c] = triangle.corners;
        const Point u = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const Point v = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const Point normal = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
            u[0] * v[1] - u[1] * v[0]};
        const float offset = -(normal[0] * a[0] + normal[1] * a[1] + normal[2] * a[2]);
        if (!triangle.two_sided && normal[0] * camera[0] + normal[1] * camera[1] +
                normal[2] * camera[2] + offset <= 0.f)
            continue;
        std::array<Vertex, 3> corners;
        std::ranges::transform(triangle.corners, corners.begin(), [&](const Point& point) {
            const auto column = [&](int index) {
                return point[0] * matrix[index] + point[1] * matrix[4 + index] +
                    point[2] * matrix[8 + index] + matrix[12 + index];
            };
            return Vertex{column(0), column(1), column(3)};
        });
        std::vector<Vertex> polygon;
        for (std::size_t corner = 0; corner != 3; ++corner)
        {
            const Vertex& from = corners[corner];
            const Vertex& to = corners[(corner + 1) % 3];
            if (from.w > near_plane)
                polygon.push_back(from);
            if ((from.w > near_plane) != (to.w > near_plane))
            {
                const float t = (near_plane - from.w) / (to.w - from.w);
                polygon.push_back(
                    {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, near_plane});
            }
        }
        for (std::size_t corner = 2; corner < polygon.size(); ++corner)
            draw({polygon[0], polygon[corner - 1], polygon[corner]});
    }
    return picture;
}

int different_pixels(const R5Occlusion& occlusion, const std::vector<float>& picture)
{
    int count = 0;
    for (int y = 0; y != R5Occlusion::Height; ++y)
    {
        for (int x = 0; x != R5Occlusion::Width; ++x)
            count += std::bit_cast<std::uint32_t>(occlusion.pixel(x, y)) !=
                std::bit_cast<std::uint32_t>(picture[y * R5Occlusion::Width + x]);
    }
    return count;
}

// Skipping what something nearer covers must not change a bit.
void each_pixel_keeps_the_nearest_depth()
{
    std::mt19937 random(11);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    int covered = 0;
    for (int scene = 0; scene != 120; ++scene)
    {
        // Large and small ones, near the camera and far away, some of them walls.
        std::vector<Triangle> triangles;
        for (int index = 0; index != 150; ++index)
        {
            const float size = std::exp(between(-1.f, scene % 4 == 1 ? 1.f : 4.f));
            const Point center = {
                between(-60.f, 60.f), between(-10.f, 20.f), between(-5.f, 150.f)};
            if (index % 3 == 0)
            {
                add_wall(triangles, center[0] - size, center[0] + size, center[1] - size,
                    center[1] + size, center[2], index % 2 == 0);
                continue;
            }
            Triangle& triangle = triangles.emplace_back();
            triangle.two_sided = index % 2 == 0;
            for (Point& corner : triangle.corners)
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    corner[axis] = center[axis] + between(-size, size);
            }
        }
        // Few of them leave gaps, many cover the whole screen.
        triangles.resize(scene % 4 == 0 ? 8 : triangles.size());
        R5Occlusion occlusion;
        occlusion.load(triangles);
        for (const float turn : {0.f, .7f, 0.f})
        {
            auto matrix = view_projection();
            for (int row = 0; row != 4; ++row)
                matrix[row * 4] += turn * matrix[row * 4 + 3];
            // The second time it can keep the picture.
            for (int time = 0; time != 2; ++time)
            {
                occlusion.draw(matrix, Camera, Near);
                assert(different_pixels(occlusion,
                    slow_picture(triangles, matrix, Camera, Near)) == 0);
            }
        }
        for (int y = 0; y != R5Occlusion::Height; ++y)
        {
            for (int x = 0; x != R5Occlusion::Width; ++x)
                covered += occlusion.pixel(x, y) != 0.f;
        }
    }
    const double share = covered / (120. * R5Occlusion::Width * R5Occlusion::Height);
    std::printf("occluders cover %.0f %% of the pixels\n", share * 100.);
    assert(share > .3 && share < .99);

    // The same camera in another level.
    R5Occlusion occlusion;
    std::vector<Triangle> triangles;
    for (const float distance : {10.f, 20.f})
    {
        triangles.clear();
        add_wall(triangles, -8.f, 8.f, 0.f, 9.f, distance);
        occlusion.load(triangles);
        occlusion.draw(view_projection(), Camera, Near);
        assert(different_pixels(occlusion,
            slow_picture(triangles, view_projection(), Camera, Near)) == 0);
    }
    // From behind, the wall hides nothing.
    occlusion.draw(view_projection(), {0.f, 2.f, 30.f}, Near);
    assert(occlusion.pixel(R5Occlusion::Width / 2, R5Occlusion::Height / 2) == 0.f);
}

// A broken file can have corners so far away that their place on the screen is no int. The
// near plane cuts these triangles, and what remains lies beside the screen.
void corners_far_away_do_no_harm()
{
    constexpr std::array<Point, 4> Sides = {
        {{1.f, 0.f, 0.f}, {-1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, -1.f, 0.f}}};
    for (const Point& side : Sides)
    {
        const auto place = [&side](float along, float across, float z) {
            return Point{side[0] * along + side[1] * across,
                Camera[1] + side[1] * along + side[0] * across, z};
        };
        std::vector<Triangle> triangles;
        add_wall(triangles, -5.f, 5.f, 0.f, 8.f, 10.f);
        triangles.push_back(
            {{place(-2.f, 0.f, -1.f), place(1e9f, 0.f, 1.f), place(1e9f, 1.f, 1.f)}, true});
        R5Occlusion occlusion;
        occlusion.load(triangles);
        occlusion.draw(view_projection(), Camera, Near);
        assert(different_pixels(occlusion,
            slow_picture(triangles, view_projection(), Camera, Near)) == 0);
    }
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
    each_pixel_keeps_the_nearest_depth();
    corners_far_away_do_no_harm();
    return 0;
}
