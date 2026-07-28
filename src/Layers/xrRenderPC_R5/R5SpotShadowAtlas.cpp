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
} // namespace xray::render::r5
