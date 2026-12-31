#pragma once

#include <array>
#include <cstdint>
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

    // Draws the occluders for a camera, or keeps the last picture if the camera has not moved.
    // The matrix multiplies row vectors.
    void draw(const std::array<float, 16>& view_projection, const Point& camera, float near_plane);
    // False only if the occluders hide the whole convex shape. Without occluders, all
    // is visible.
    bool visible(std::span<const Point> corners) const noexcept;
    bool box_visible(const Point& minimum, const Point& maximum) const noexcept;
    bool sphere_visible(const Point& center, float radius) const noexcept;

    // 1/w of the occluder in a pixel, and 0 without one.
    float pixel(int x, int y) const noexcept { return pixels_[y * Width + x]; }

    static constexpr int Width = 256;
    static constexpr int Height = 144;

private:
    static constexpr int Block = 8;
    struct Vertex
    {
        float x, y, w;
    };
    Vertex project(const Point& point) const noexcept;
    struct Corner
    {
        double x, y, depth;
    };
    // A triangle on the screen, and the depth of its nearest corner.
    struct Drawable
    {
        std::array<Corner, 3> corners;
        double nearest;
        // It can cover a whole block.
        bool large;
    };
    void add_drawable(const std::array<Vertex, 3>& corners);
    void draw_triangle(const Drawable& triangle) noexcept;

    std::vector<Triangle> triangles_;
    std::vector<std::array<float, 4>> planes_;
    std::vector<Drawable> drawables_;
    std::vector<std::uint64_t> order_;
    std::array<float, 16> view_projection_ = {};
    Point camera_ = {};
    float near_plane_ = 0.f;
    bool drawn_ = false;
    // 1/w of the occluder in each pixel, and 0 without one. No pixel of a block has less
    // than its entry in blocks_, which answers most questions at once.
    std::vector<float> pixels_;
    std::vector<float> blocks_;
};
} // namespace xray::render::r5
