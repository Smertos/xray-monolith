#include "R5Occlusion.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <emmintrin.h>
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
    if (drawn_ && view_projection_ == view_projection && camera_ == camera &&
        near_plane_ == near_plane)
        return;
    drawn_ = false;
    if (triangles_.empty())
        return;
    view_projection_ = view_projection;
    camera_ = camera;
    near_plane_ = near_plane;
    std::ranges::fill(pixels_, 0.f);
    std::ranges::fill(blocks_, 0.f);
    drawables_.clear();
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
            add_drawable({polygon[0], polygon[corner - 1], polygon[corner]});
    }
    // The large ones first, near to far, so that most of the others have nothing to change
    // any more. Each pixel keeps the nearest depth, so the order does not change the result.
    order_.clear();
    for (std::uint32_t index = 0; index != drawables_.size(); ++index)
    {
        // Positive floats have the order of their bits.
        const float nearest = static_cast<float>(drawables_[index].nearest);
        if (drawables_[index].large)
            order_.push_back(std::uint64_t{~std::bit_cast<std::uint32_t>(nearest)} << 32 | index);
    }
    std::ranges::sort(order_);
    for (const std::uint64_t entry : order_)
        draw_triangle(drawables_[static_cast<std::uint32_t>(entry)]);
    for (const Drawable& triangle : drawables_)
    {
        if (!triangle.large)
            draw_triangle(triangle);
    }
    drawn_ = true;
}

void R5Occlusion::add_drawable(const std::array<Vertex, 3>& corners)
{
    Drawable& triangle = drawables_.emplace_back();
    std::ranges::transform(corners, triangle.corners.begin(), [](const Vertex& corner) {
        const double depth = 1. / corner.w;
        return Corner{(corner.x * depth * .5 + .5) * Width - .5,
            (.5 - corner.y * depth * .5) * Height - .5, depth};
    });
    const auto& [a, b, c] = triangle.corners;
    triangle.nearest = std::max({a.depth, b.depth, c.depth});
    const auto [left, right] = std::minmax({a.x, b.x, c.x});
    const auto [top, bottom] = std::minmax({a.y, b.y, c.y});
    triangle.large = right - left >= Block - 1 && bottom - top >= Block - 1;
}

// Covers the pixels whose center is inside. Neighbors have the same edge, so that no
// gap appears between them.
void R5Occlusion::draw_triangle(const Drawable& triangle) noexcept
{
    std::array<Corner, 3> v = triangle.corners;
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
    // Beside the screen, or not a number. Such a corner can be too far away for an int.
    if (!(right >= 0. && left <= Width - 1. && bottom >= 0. && top <= Height - 1.))
        return;
    const int first_x = static_cast<int>(std::ceil(std::max(left, 0.)));
    const int last_x = static_cast<int>(std::floor(std::min(right, Width - 1.)));
    const int first_y = static_cast<int>(std::ceil(std::max(top, 0.)));
    const int last_y = static_cast<int>(std::floor(std::min(bottom, Height - 1.)));
    if (first_x > last_x || first_y > last_y)
        return;
    const double farthest = std::min({v[0].depth, v[1].depth, v[2].depth});
    // 1/w is linear on the screen.
    const double du = ((v[1].depth - v[0].depth) * (v[2].y - v[0].y) -
        (v[2].depth - v[0].depth) * (v[1].y - v[0].y)) / area;
    const double dv = ((v[2].depth - v[0].depth) * (v[1].x - v[0].x) -
        (v[1].depth - v[0].depth) * (v[2].x - v[0].x)) / area;
    const double corner_offset = .5 * (std::abs(du) + std::abs(dv));
    // A little more than any depth of this triangle, so that rounding cannot lose a pixel.
    constexpr double Margin = 1. + 1e-5;
    const float nearest = static_cast<float>(triangle.nearest * Margin);
    for (int block_y = first_y / Block; block_y <= last_y / Block; ++block_y)
    {
        float* const blocks = &blocks_[block_y * (Width / Block)];
        // The blocks at both ends that something nearer covers already.
        int first_block = first_x / Block;
        int last_block = last_x / Block;
        while (first_block <= last_block && blocks[first_block] >= nearest)
            ++first_block;
        while (first_block <= last_block && blocks[last_block] >= nearest)
            --last_block;
        if (first_block > last_block)
            continue;
        // The part of each row between the edges.
        std::array<int, Block> begins;
        std::array<int, Block> ends;
        const int from_y = std::max(first_y, block_y * Block);
        const int to_y = std::min(last_y, block_y * Block + Block - 1);
        for (int y = from_y; y <= to_y; ++y)
        {
            double begin = std::max(first_x, first_block * Block);
            double end = std::min(last_x, last_block * Block + Block - 1);
            for (std::size_t edge = 0; edge != 3; ++edge)
            {
                const Corner& a = v[edge];
                const Corner& b = v[(edge + 1) % 3];
                // Inside is where (b - a) x (p - a) is not negative.
                const double slope = a.y - b.y;
                const double value = (b.x - a.x) * (y - a.y) + slope * -a.x;
                if (slope > 0.)
                    begin = std::max(begin, -value / slope);
                else if (slope < 0.)
                    end = std::min(end, -value / slope);
                else if (value < 0.)
                    end = -1.;
            }
            begins[y - from_y] = static_cast<int>(std::ceil(std::min(begin, double{Width})));
            ends[y - from_y] = static_cast<int>(std::floor(std::max(end, -1.)));
        }
        for (int block = first_block; block <= last_block; ++block)
        {
            const int first_column = block * Block;
            // No depth in this block is above the one in its nearest corner.
            const double bound = v[0].depth + du * (first_column + 3.5 - v[0].x) +
                dv * (block_y * Block + 3.5 - v[0].y) + 3. * (std::abs(du) + std::abs(dv));
            if (blocks[block] >= std::min(nearest,
                    static_cast<float>(std::max(bound, farthest) * Margin)))
                continue;
            for (int y = from_y; y <= to_y; ++y)
            {
                const int begin = std::max(begins[y - from_y], first_column);
                const int end = std::min(ends[y - from_y], first_column + Block - 1);
                for (int x = begin; x <= end; ++x)
                {
                    const double depth = v[0].depth + du * (x - v[0].x) + dv * (y - v[0].y);
                    float& pixel = pixels_[y * Width + x];
                    pixel = std::max(pixel,
                        static_cast<float>(std::max(depth - corner_offset, farthest)));
                }
            }
            // A small one covers no block, so the smallest pixel would seldom be another one.
            if (!triangle.large)
                continue;
            __m128 smallest = _mm_set1_ps(std::numeric_limits<float>::max());
            for (int row = 0; row != Block; ++row)
            {
                const float* const pixels =
                    &pixels_[(block_y * Block + row) * Width + first_column];
                smallest = _mm_min_ps(
                    smallest, _mm_min_ps(_mm_loadu_ps(pixels), _mm_loadu_ps(pixels + 4)));
            }
            smallest = _mm_min_ps(smallest, _mm_movehl_ps(smallest, smallest));
            blocks[block] =
                _mm_cvtss_f32(_mm_min_ss(smallest, _mm_shuffle_ps(smallest, smallest, 1)));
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
