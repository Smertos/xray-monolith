#include "R5SpotShadowAtlas.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace xray::render::r5
{
namespace
{
struct Point
{
    std::uint32_t x = 0;
    std::uint32_t y = 0;
};

struct Rect
{
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t size = 0;
};

bool intersects(const Rect& left, const Rect& right) noexcept
{
    return left.x + left.size > right.x &&
        right.x + right.size > left.x &&
        left.y + left.size > right.y &&
        right.y + right.size > left.y;
}

class PageAllocator
{
public:
    bool push(std::uint32_t size, Rect& result)
    {
        if (size <= 4 || size > R5SpotShadowAtlasExtent)
            return false;
        if (rectangles_.empty())
        {
            result = {0, 0, size};
            add(result);
            return true;
        }
        for (std::size_t index = 0; index < critical_points_.size();
             ++index)
        {
            const Point point = critical_points_[index];
            const Rect candidate = {point.x, point.y, size};
            if (candidate.x + size > R5SpotShadowAtlasExtent ||
                candidate.y + size > R5SpotShadowAtlasExtent)
            {
                continue;
            }
            bool occupied = false;
            for (const Rect& rectangle : rectangles_)
            {
                if (intersects(candidate, rectangle))
                {
                    occupied = true;
                    break;
                }
            }
            if (occupied)
                continue;
            critical_points_.erase(critical_points_.begin() + index);
            result = candidate;
            add(result);
            return true;
        }
        return false;
    }

private:
    void add(const Rect& rectangle)
    {
        rectangles_.push_back(rectangle);
        const Point right = {
            rectangle.x + rectangle.size, rectangle.y};
        const Point down = {
            rectangle.x, rectangle.y + rectangle.size};
        if (right.x < R5SpotShadowAtlasExtent &&
            right.y < R5SpotShadowAtlasExtent)
        {
            critical_points_.push_back(right);
        }
        if (down.x < R5SpotShadowAtlasExtent &&
            down.y < R5SpotShadowAtlasExtent)
        {
            critical_points_.push_back(down);
        }
    }

    std::vector<Rect> rectangles_;
    std::vector<Point> critical_points_;
};

float length(float x, float y, float z) noexcept
{
    return std::sqrt(x * x + y * y + z * z);
}
} // namespace

std::uint32_t r4_spot_shadow_size(const SpotShadowSizeInput& input,
    const SpotShadowSizeSettings& settings,
    std::uint32_t cached_size) noexcept
{
    const float direction_length = length(input.light_direction[0],
        input.light_direction[1], input.light_direction[2]);
    const float direction_scale =
        direction_length > std::numeric_limits<float>::epsilon() ?
        1.f / direction_length : 0.f;
    const float half_cone = input.cone * .5f;
    const float cosine = std::cos(half_cone);
    const float sphere_radius = input.cone >= 1.5707963267948966f ?
        input.range * std::tan(half_cone) :
        input.range / (2.f * cosine * cosine);
    const float center_distance = input.cone >= 1.5707963267948966f ?
        input.range : sphere_radius;
    const float center[3] = {
        input.light_position[0] +
            input.light_direction[0] * direction_scale * center_distance,
        input.light_position[1] +
            input.light_direction[1] * direction_scale * center_distance,
        input.light_position[2] +
            input.light_direction[2] * direction_scale * center_distance,
    };
    const float distance = std::max(0.f,
        length(input.camera_position[0] - center[0],
            input.camera_position[1] - center[1],
            input.camera_position[2] - center[2]) - sphere_radius);
    const float screen_area = std::clamp(
        input.range * input.range / (1.f + distance * distance),
        0.f, 1.f);
    const float average =
        (input.color[0] + input.color[1] + input.color[2]) / 3.f;
    const float luminance = input.color[0] * .2125f +
        input.color[1] * .7154f + input.color[2] * .0721f;
    const float intensity = std::max(0.f, (average + luminance) * .5f);
    const float size_factor = std::max(0.f, input.range / 8.f);
    const float wide_factor =
        std::max(0.f, input.cone / 1.5707963267948966f);
    const float factor = settings.quality *
        std::sqrt(screen_area) *
        std::pow(intensity, 1.f / 16.f) *
        std::pow(size_factor, 1.f / 4.f) *
        std::sqrt(wide_factor);
    const std::uint32_t maximum = std::clamp(settings.maximum,
        std::uint32_t{5}, R5SpotShadowAtlasExtent);
    const std::uint32_t minimum =
        std::clamp(settings.minimum, std::uint32_t{5}, maximum);
    const auto raw_size = static_cast<std::uint32_t>(
        std::max(0.f, std::floor(
            factor * static_cast<float>(R5SpotShadowOptimalSize))));
    const std::uint32_t size = std::clamp(raw_size, minimum, maximum);
    if (cached_size < minimum || cached_size > maximum)
        return size;
    const std::uint32_t epsilon = static_cast<std::uint32_t>(
        std::ceil(static_cast<float>(size) * .01f));
    const std::uint32_t difference =
        size > cached_size ? size - cached_size : cached_size - size;
    return difference >= epsilon ? size : cached_size;
}

bool pack_r4_spot_shadow_tiles(
    std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles,
    std::uint32_t& page_count) noexcept
{
    tiles.clear();
    page_count = 0;
    std::vector<SpotShadowTileRequest> sorted(
        requests.begin(), requests.end());
    for (const SpotShadowTileRequest& request : sorted)
    {
        if (request.light_identity == 0 || request.size <= 4 ||
            request.size > R5SpotShadowAtlasExtent)
        {
            return false;
        }
    }
    std::stable_sort(sorted.begin(), sorted.end(),
        [](const SpotShadowTileRequest& left,
            const SpotShadowTileRequest& right) {
            return left.size > right.size;
        });
    std::vector<PageAllocator> pages;
    tiles.reserve(sorted.size());
    for (const SpotShadowTileRequest& request : sorted)
    {
        Rect rectangle;
        std::uint32_t page = 0;
        for (; page < pages.size(); ++page)
        {
            if (pages[page].push(request.size, rectangle))
                break;
        }
        if (page == pages.size())
        {
            pages.emplace_back();
            if (!pages.back().push(request.size, rectangle))
                return false;
        }
        tiles.push_back({
            request.light_identity, page,
            rectangle.x, rectangle.y, rectangle.size});
    }
    page_count = static_cast<std::uint32_t>(pages.size());
    return true;
}

bool fit_r5_spot_shadow_tiles(std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles) noexcept
{
    std::vector<SpotShadowTileRequest> scaled(requests.begin(), requests.end());
    for (float scale = 1.f;; scale *= .85f)
    {
        bool smallest = true;
        for (std::size_t index = 0; index != scaled.size(); ++index)
        {
            scaled[index].size = std::min(requests[index].size,
                std::max(R5SpotShadowSmallestSize, static_cast<std::uint32_t>(
                    static_cast<float>(requests[index].size) * scale)));
            smallest = smallest && scaled[index].size <= R5SpotShadowSmallestSize;
        }
        std::uint32_t pages = 0;
        if (!pack_r4_spot_shadow_tiles(scaled, tiles, pages))
            break;
        if (pages <= R5SpotShadowPageCount)
            return true;
        if (smallest)
            break;
    }
    tiles.clear();
    return false;
}

R5SpotProjection r4_spot_projection(const FrameLight& light) noexcept
{
    using Vector = std::array<float, 3>;
    const auto dot = [](const Vector& left, const Vector& right) {
        return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
    };
    const auto cross = [](const Vector& left, const Vector& right) {
        return Vector{left[1] * right[2] - left[2] * right[1],
            left[2] * right[0] - left[0] * right[2],
            left[0] * right[1] - left[1] * right[0]};
    };
    const auto normalize = [&dot](Vector vector) {
        const float magnitude = std::sqrt(dot(vector, vector));
        for (float& component : vector)
            component /= magnitude;
        return vector;
    };
    const Vector position = {light.position[0], light.position[1], light.position[2]};
    Vector axis = {light.direction[0], light.direction[1], light.direction[2]};
    axis = dot(axis, axis) > 1e-12f ? normalize(axis) : Vector{0.f, 0.f, 1.f};
    Vector right = {light.right[0], light.right[1], light.right[2]};
    Vector up;
    // A right vector along the axis would leave no basis; R4 does not check.
    if (const Vector given = cross(axis, right); dot(given, given) > 1e-5f)
        up = normalize(given);
    else
    {
        up = std::abs(axis[1]) > .99f ? Vector{0.f, 0.f, 1.f} : Vector{0.f, 1.f, 0.f};
        up = normalize(cross(axis, normalize(cross(up, axis))));
    }
    right = cross(up, axis);

    // R4 widens the frustum of spots by 3.5 degrees for its shadow filter.
    const float tangent = std::tan((light.cone + .0610865f) * .5f);
    const float near_plane = std::max(light.virtual_size, .01f);
    const float far_plane = std::max(light.range, near_plane) + .001f;
    const float depth_scale = far_plane / (far_plane - near_plane);
    const auto row = [&](const Vector& direction, float scale, float offset) {
        return std::array<float, 4>{direction[0] * scale, direction[1] * scale,
            direction[2] * scale, offset - dot(direction, position) * scale};
    };
    const std::array<std::array<float, 4>, 4> rows = {row(right, 1.f / tangent, 0.f),
        row(up, 1.f / tangent, 0.f), row(axis, depth_scale, -near_plane * depth_scale),
        row(axis, 1.f, 0.f)};
    R5SpotProjection result;
    for (std::size_t index = 0; index != result.view_projection.size(); ++index)
        result.view_projection[index] = rows[index / 4][index % 4];
    result.axis = axis;
    result.width_per_metre = 2.f * tangent;
    return result;
}

R5GpuLocalShadowRecord r5_local_shadow_record(
    const R5SpotProjection& projection, const SpotShadowTile* tile) noexcept
{
    R5GpuLocalShadowRecord record;
    record.view_projection = projection.view_projection;
    std::copy_n(projection.axis.begin(), 3, record.axis_and_texel.begin());
    if (!tile)
        return record;
    const float size = static_cast<float>(tile->size);
    const std::array<float, 2> first = {
        static_cast<float>(tile->page * R5SpotShadowAtlasExtent + tile->x),
        static_cast<float>(tile->y)};
    constexpr std::array<float, 2> extent = {
        static_cast<float>(R5SpotShadowPageCount * R5SpotShadowAtlasExtent),
        static_cast<float>(R5SpotShadowAtlasExtent)};
    for (std::size_t axis = 0; axis != 2; ++axis)
    {
        record.atlas_transform[axis] = size / extent[axis];
        record.atlas_transform[axis + 2] = (2.f * first[axis] + size) / extent[axis] - 1.f;
        record.tile_texels[axis] = first[axis];
        record.tile_texels[axis + 2] = first[axis] + size - 1.f;
    }
    record.axis_and_texel[3] = projection.width_per_metre / size;
    return record;
}
} // namespace xray::render::r5
