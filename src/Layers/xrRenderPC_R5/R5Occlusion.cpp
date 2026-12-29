#include "R5Occlusion.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace xray::render::r5
{
namespace
{
// The occluders are simpler than the walls around them, and in some levels they stand a
// little before the wall. What is hidden must be this many metres behind them, or a
// window in the wall could vanish.
constexpr float DepthMargin = .5f;
} // namespace

void R5Occlusion::load(std::vector<Triangle> triangles)
{
    clear();
    planes_.reserve(triangles.size());
    std::erase_if(triangles, [this](const Triangle& triangle) {
        const auto& [a, b, c] = triangle.corners;
        const Point u = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const Point v = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const Point normal = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
            u[0] * v[1] - u[1] * v[0]};
        const float length = std::hypot(normal[0], normal[1], normal[2]);
        // Also not a number.
        if (!(length > 1e-6f) || !std::isfinite(length))
            return true;
        planes_.push_back({normal[0], normal[1], normal[2],
            -(normal[0] * a[0] + normal[1] * a[1] + normal[2] * a[2])});
        return false;
    });
    triangles_ = std::move(triangles);
    pixels_.resize(Width * Height);
    blocks_.resize(Width / Block * Height / Block);
}

void R5Occlusion::clear() noexcept
{
    triangles_.clear();
    planes_.clear();
    drawn_ = false;
}

R5Occlusion::Vertex R5Occlusion::project(const Point& point) const noexcept
{
    const auto column = [&](int index) {
        return point[0] * view_projection_[index] + point[1] * view_projection_[4 + index] +
            point[2] * view_projection_[8 + index] + view_projection_[12 + index];
    };
    return {column(0), column(1), column(3)};
}

void R5Occlusion::draw(
    const std::array<float, 16>& view_projection, const Point& camera, float near_plane)
{
    drawn_ = false;
    if (triangles_.empty())
        return;
    view_projection_ = view_projection;
    std::ranges::fill(pixels_, 0.f);
    for (std::size_t index = 0; index != triangles_.size(); ++index)
    {
        const Triangle& triangle = triangles_[index];
        const auto& plane = planes_[index];
        if (!triangle.two_sided && plane[0] * camera[0] + plane[1] * camera[1] +
                plane[2] * camera[2] + plane[3] <= 0.f)
            continue;
        std::array<Vertex, 3> corners;
        std::ranges::transform(triangle.corners, corners.begin(),
            [this](const Point& point) { return project(point); });
        const auto outside = [&](auto&& test) { return std::ranges::all_of(corners, test); };
        if (outside([near_plane](const Vertex& v) { return v.w <= near_plane; }) ||
            outside([](const Vertex& v) { return v.x < -v.w; }) ||
            outside([](const Vertex& v) { return v.x > v.w; }) ||
            outside([](const Vertex& v) { return v.y < -v.w; }) ||
            outside([](const Vertex& v) { return v.y > v.w; }))
            continue;
        // The near plane cuts a triangle into at most two.
        std::array<Vertex, 4> polygon;
        std::size_t count = 0;
        for (std::size_t corner = 0; corner != 3; ++corner)
        {
            const Vertex& a = corners[corner];
            const Vertex& b = corners[(corner + 1) % 3];
            if (a.w > near_plane)
                polygon[count++] = a;
            if ((a.w > near_plane) != (b.w > near_plane))
            {
                const float t = (near_plane - a.w) / (b.w - a.w);
                polygon[count++] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, near_plane};
            }
        }
        for (std::size_t corner = 2; corner < count; ++corner)
            draw_triangle({polygon[0], polygon[corner - 1], polygon[corner]});
    }
    for (int y = 0; y != Height / Block; ++y)
    {
        for (int x = 0; x != Width / Block; ++x)
        {
            float farthest = std::numeric_limits<float>::max();
            for (int row = 0; row != Block; ++row)
            {
                const float* pixels = &pixels_[(y * Block + row) * Width + x * Block];
                farthest = std::min(farthest, *std::min_element(pixels, pixels + Block));
            }
            blocks_[y * (Width / Block) + x] = farthest;
        }
    }
    drawn_ = true;
}

// Covers the pixels whose center is inside. Neighbors have the same edge, so that no
// gap appears between them.
void R5Occlusion::draw_triangle(const std::array<Vertex, 3>& corners) noexcept
{
    struct Corner
    {
        double x, y, depth;
    };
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
    const auto [left, right] = std::minmax({v[0].x, v[1].x, v[2].x});
    const auto [top, bottom] = std::minmax({v[0].y, v[1].y, v[2].y});
    const int first_x = static_cast<int>(std::ceil(std::max(left, 0.)));
    const int last_x = static_cast<int>(std::floor(std::min(right, Width - 1.)));
    const int first_y = static_cast<int>(std::ceil(std::max(top, 0.)));
    const int last_y = static_cast<int>(std::floor(std::min(bottom, Height - 1.)));
    const double farthest = std::min({v[0].depth, v[1].depth, v[2].depth});
    // 1/w is linear on the screen.
    const double du = ((v[1].depth - v[0].depth) * (v[2].y - v[0].y) -
        (v[2].depth - v[0].depth) * (v[1].y - v[0].y)) / area;
    const double dv = ((v[2].depth - v[0].depth) * (v[1].x - v[0].x) -
        (v[1].depth - v[0].depth) * (v[2].x - v[0].x)) / area;
    const double corner_offset = .5 * (std::abs(du) + std::abs(dv));
    for (int y = first_y; y <= last_y; ++y)
    {
        // The part of the row between the edges.
        double begin = first_x;
        double end = last_x;
        for (std::size_t edge = 0; edge != 3; ++edge)
        {
            const Corner& a = v[edge];
            const Corner& b = v[(edge + 1) % 3];
            // Inside is where (b - a) x (p - a) is not negative.
            const double slope = a.y - b.y;
            const double value = (b.x - a.x) * (y - a.y) + slope * -a.x;
            if (slope > 0.)
                begin = std::max(begin, std::ceil(-value / slope));
            else if (slope < 0.)
                end = std::min(end, std::floor(-value / slope));
            else if (value < 0.)
                end = -1.;
        }
        float* const row = &pixels_[y * Width];
        for (int x = static_cast<int>(begin); x <= static_cast<int>(end); ++x)
        {
            const double depth = v[0].depth + du * (x - v[0].x) + dv * (y - v[0].y);
            row[x] = std::max(row[x],
                static_cast<float>(std::max(depth - corner_offset, farthest)));
        }
    }
}

bool R5Occlusion::visible(std::span<const Point> corners) const noexcept
{
    if (!drawn_)
        return true;
    float left = std::numeric_limits<float>::max(), top = left;
    float right = -left, bottom = -left, nearest = left;
    for (const Point& corner : corners)
    {
        const Vertex vertex = project(corner);
        // At or behind the camera, and also not a number.
        if (!(vertex.w > DepthMargin))
            return true;
        const float depth = 1.f / vertex.w;
        const float x = (vertex.x * depth * .5f + .5f) * Width - .5f;
        const float y = (.5f - vertex.y * depth * .5f) * Height - .5f;
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
        nearest = std::min(nearest, vertex.w);
    }
    // One pixel more on each side, because the edge of an occluder covers a part of its
    // pixels only. What is outside the screen does not matter.
    if (!(right >= -1.f && left <= Width && bottom >= -1.f && top <= Height))
        return true;
    const int first_x = static_cast<int>(std::floor(std::max(left - 1.f, 0.f)));
    const int last_x = static_cast<int>(std::ceil(std::min(right + 1.f, Width - 1.f)));
    const int first_y = static_cast<int>(std::floor(std::max(top - 1.f, 0.f)));
    const int last_y = static_cast<int>(std::ceil(std::min(bottom + 1.f, Height - 1.f)));
    const float limit = 1.f / (nearest - DepthMargin);
    for (int block_y = first_y / Block; block_y <= last_y / Block; ++block_y)
    {
        for (int block_x = first_x / Block; block_x <= last_x / Block; ++block_x)
        {
            if (blocks_[block_y * (Width / Block) + block_x] > limit)
                continue;
            const int end_y = std::min(last_y, block_y * Block + Block - 1);
            const int end_x = std::min(last_x, block_x * Block + Block - 1);
            for (int y = std::max(first_y, block_y * Block); y <= end_y; ++y)
            {
                for (int x = std::max(first_x, block_x * Block); x <= end_x; ++x)
                {
                    if (!(pixels_[y * Width + x] > limit))
                        return true;
                }
            }
        }
    }
    return false;
}

bool R5Occlusion::box_visible(const Point& minimum, const Point& maximum) const noexcept
{
    std::array<Point, 8> corners;
    for (std::size_t corner = 0; corner != corners.size(); ++corner)
    {
        for (std::size_t axis = 0; axis != 3; ++axis)
            corners[corner][axis] = (corner >> axis & 1) != 0 ? maximum[axis] : minimum[axis];
    }
    return visible(corners);
}

bool R5Occlusion::sphere_visible(const Point& center, float radius) const noexcept
{
    return box_visible({center[0] - radius, center[1] - radius, center[2] - radius},
        {center[0] + radius, center[1] + radius, center[2] + radius});
}
} // namespace xray::render::r5
