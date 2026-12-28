#pragma once

#ifndef XR_MODULES
#include "R5GameplayScene.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace xray::render::r5
{
struct R5WallmarkVertex
{
    std::array<float, 3> position = {};
    std::array<float, 2> uv = {};
};

template <class Texture, class Vertex>
struct R5Wallmark
{
    Texture texture;
    // A new mark replaces one with the same texture and nearly the same center.
    std::array<float, 3> center = {};
    float radius = 0.f;
    float start_time = 0.f;
    // Seconds; R4InfiniteWallmark never fades.
    float lifetime = 0.f;
    std::vector<Vertex> vertices;
};

inline constexpr float R4InfiniteWallmark = -1.f;

// 0 for a new mark, 1 at the end of its life.
template <class Mark>
float r5_wallmark_age(const Mark& mark, float now) noexcept
{
    return mark.lifetime == R4InfiniteWallmark ?
        0.f : std::max((now - mark.start_time) / mark.lifetime, 0.f);
}

// Wallmarks in order of creation. R4 bounds them only by their lifetime; this
// store also drops the oldest marks when it exceeds a mark or vertex count.
template <class Texture, class Vertex>
class R5WallmarkStore
{
public:
    using Mark = R5Wallmark<Texture, Vertex>;

    R5WallmarkStore(std::size_t max_marks, std::size_t max_vertices) noexcept :
        max_marks_(max_marks), max_vertices_(max_vertices)
    {
    }

    void add(Mark mark)
    {
        if (mark.vertices.empty() || mark.vertices.size() > max_vertices_)
            return;
        std::erase_if(marks_, [&mark](const Mark& other) {
            return other.texture == mark.texture &&
                std::ranges::equal(other.center, mark.center,
                    [](float left, float right) {
                        return std::abs(left - right) < 0.02f;
                    });
        });
        marks_.push_back(std::move(mark));
        while (marks_.size() > max_marks_ || vertex_count() > max_vertices_)
            marks_.erase(marks_.begin());
    }
    void remove_expired(float now)
    {
        std::erase_if(marks_, [now](const Mark& mark) {
            return !(r5_wallmark_age(mark, now) < 1.f);
        });
    }
    void clear() noexcept { marks_.clear(); }
    const std::vector<Mark>& marks() const noexcept { return marks_; }
    std::size_t vertex_count() const noexcept
    {
        std::size_t count = 0;
        for (const Mark& mark : marks_)
            count += mark.vertices.size();
        return count;
    }

private:
    std::size_t max_marks_;
    std::size_t max_vertices_;
    std::vector<Mark> marks_;
};

// The visible marks of one texture in one frame, as a triangle list.
template <class Texture>
struct R5WallmarkBatch
{
    Texture texture;
    std::vector<R5CanonicalVertex> vertices;
};

template <class Texture>
std::vector<R5CanonicalVertex>& r5_wallmark_batch(
    std::vector<R5WallmarkBatch<Texture>>& batches, const Texture& texture)
{
    const auto found =
        std::ranges::find(batches, texture, &R5WallmarkBatch<Texture>::texture);
    return found != batches.end() ?
        found->vertices : batches.emplace_back(texture).vertices;
}

inline R5CanonicalVertex r5_wallmark_vertex(const std::array<float, 3>& position,
    const std::array<float, 2>& uv, float age) noexcept
{
    R5CanonicalVertex vertex;
    vertex.position = position;
    // vs_wallmark reads the age from the alpha of the packed normal.
    vertex.normal_hemi = static_cast<std::uint32_t>(
        std::clamp(age, 0.f, 1.f) * 255.f) << 24U;
    vertex.uv0 = uv;
    vertex.lod_uv1 = uv;
    return vertex;
}

// Appends the triangles that face the camera, as R4 back-face culling does. A
// mark on a one-sided wall must not show from behind.
template <class Mark>
void r5_append_facing_wallmark(const Mark& mark, float age,
    const std::array<float, 3>& camera, std::vector<R5CanonicalVertex>& vertices)
{
    for (std::size_t index = 0; index + 2 < mark.vertices.size(); index += 3)
    {
        const auto& a = mark.vertices[index].position;
        const auto& b = mark.vertices[index + 1].position;
        const auto& c = mark.vertices[index + 2].position;
        const std::array<float, 3> u = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const std::array<float, 3> v = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const float facing =
            (u[1] * v[2] - u[2] * v[1]) * (camera[0] - a[0]) +
            (u[2] * v[0] - u[0] * v[2]) * (camera[1] - a[1]) +
            (u[0] * v[1] - u[1] * v[0]) * (camera[2] - a[2]);
        if (!(facing > 0.f))
            continue;
        for (std::size_t corner = 0; corner != 3; ++corner)
        {
            const auto& vertex = mark.vertices[index + corner];
            vertices.push_back(r5_wallmark_vertex(vertex.position, vertex.uv, age));
        }
    }
}
} // namespace xray::render::r5
