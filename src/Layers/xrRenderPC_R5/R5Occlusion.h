#pragma once

#include <array>
#include <span>
#include <vector>

namespace xray::render::r5
{
// Hides what is behind hills and buildings, like HOM of R4. The occluders are the
// triangles of level.hom, which lie inside the solid parts of the level.
class R5Occlusion final
{
public:
    using Point = std::array<float, 3>;
    struct Triangle
    {
        std::array<Point, 3> corners;
        // Otherwise only the side with the normal hides something.
        bool two_sided = false;
    };

    void load(std::vector<Triangle> triangles);
    void clear() noexcept;

    // Draws the occluders for a camera. The matrix multiplies row vectors.
    void draw(const std::array<float, 16>& view_projection, const Point& camera, float near_plane);
    // False only if the occluders hide the whole convex shape. Without occluders, all
    // is visible.
    bool visible(std::span<const Point> corners) const noexcept;
    bool box_visible(const Point& minimum, const Point& maximum) const noexcept;
    bool sphere_visible(const Point& center, float radius) const noexcept;

    static constexpr int Width = 256;
    static constexpr int Height = 144;

private:
    static constexpr int Block = 8;
    struct Vertex
    {
        float x, y, w;
    };
    Vertex project(const Point& point) const noexcept;
    void draw_triangle(const std::array<Vertex, 3>& corners) noexcept;

    std::vector<Triangle> triangles_;
    std::vector<std::array<float, 4>> planes_;
    std::array<float, 16> view_projection_ = {};
    bool drawn_ = false;
    // 1/w of the occluder in each pixel, and 0 without one. The smallest of each block
    // answers most questions at once.
    std::vector<float> pixels_;
    std::vector<float> blocks_;
};
} // namespace xray::render::r5
