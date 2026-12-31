#include "R5SpotShadowAtlas.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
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

    // Keeps a rectangle of an earlier packing.
    void keep(const Rect& rectangle)
    {
        if (rectangles_.empty())
            critical_points_.push_back({0, 0});
        add(rectangle);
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

std::uint32_t r4_spot_shadow_size(const FrameLight& input,
    const float camera_position[3], const SpotShadowSizeSettings& settings,
    std::uint32_t cached_size) noexcept
{
    const std::array<float, 4> sphere = r4_light_sphere(input);
    const float distance = std::max(0.f,
        length(camera_position[0] - sphere[0], camera_position[1] - sphere[1],
            camera_position[2] - sphere[2]) - sphere[3]);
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
        std::ceil(static_cast<float>(size) * settings.tolerance));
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
            rectangle.x, rectangle.y, rectangle.size, request.size});
    }
    page_count = static_cast<std::uint32_t>(pages.size());
    return true;
}

namespace
{
// How far the tiles had to shrink.
float spot_shadow_tile_scale(const std::vector<SpotShadowTile>& tiles)
{
    float scale = 1.f;
    for (const SpotShadowTile& tile : tiles)
    {
        scale = std::min(scale,
            static_cast<float>(tile.size) / static_cast<float>(tile.requested_size));
    }
    return scale;
}

// Adds the new maps to the tiles of the previous frame, at the scale of the
// others. False if one has no room.
bool keep_spot_shadow_tiles(std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles)
{
    std::array<PageAllocator, R5SpotShadowPageCount> pages;
    std::vector<SpotShadowTile> result;
    std::vector<SpotShadowTileRequest> added;
    for (const SpotShadowTileRequest& request : requests)
    {
        const auto kept = std::ranges::find(
            tiles, request.light_identity, &SpotShadowTile::light_identity);
        if (kept == tiles.end() || kept->requested_size != request.size)
        {
            added.push_back(request);
            continue;
        }
        pages[kept->page].keep({kept->x, kept->y, kept->size});
        result.push_back(*kept);
    }
    if (result.empty())
        return false;
    const float scale = spot_shadow_tile_scale(result);
    std::ranges::stable_sort(added, std::ranges::greater{}, &SpotShadowTileRequest::size);
    for (const SpotShadowTileRequest& request : added)
    {
        const std::uint32_t size = std::min(request.size,
            std::max(R5SpotShadowSmallestSize, static_cast<std::uint32_t>(
                std::ceil(static_cast<float>(request.size) * scale))));
        Rect rectangle;
        std::uint32_t page = 0;
        while (page != pages.size() && !pages[page].push(size, rectangle))
            ++page;
        if (page == pages.size())
            return false;
        result.push_back({request.light_identity, page, rectangle.x, rectangle.y,
            rectangle.size, request.size});
    }
    tiles = std::move(result);
    return true;
}

constexpr std::uint64_t AtlasTexels =
    std::uint64_t{R5SpotShadowPageCount} * R5SpotShadowAtlasExtent * R5SpotShadowAtlasExtent;

// Places all maps anew, at the largest common scale that fits.
bool repack_spot_shadow_tiles(std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles)
{
    std::vector<SpotShadowTileRequest> scaled(requests.begin(), requests.end());
    for (float scale = 1.f;; scale *= .85f)
    {
        bool smallest = true;
        std::uint32_t largest = 0;
        std::uint64_t texels = 0;
        for (std::size_t index = 0; index != scaled.size(); ++index)
        {
            scaled[index].size = std::min(requests[index].size,
                std::max(R5SpotShadowSmallestSize, static_cast<std::uint32_t>(
                    static_cast<float>(requests[index].size) * scale)));
            smallest = smallest && scaled[index].size <= R5SpotShadowSmallestSize;
            largest = std::max(largest, scaled[index].size);
            texels += std::uint64_t{scaled[index].size} * scaled[index].size;
        }
        // Packing thousands of maps is slow, so skip a scale at which they cannot
        // fit. The packer rejects a map that is larger than a page.
        if (texels > AtlasTexels && largest <= R5SpotShadowAtlasExtent)
        {
            if (smallest)
                break;
            continue;
        }
        std::uint32_t pages = 0;
        if (!pack_r4_spot_shadow_tiles(scaled, tiles, pages))
            break;
        if (pages <= R5SpotShadowPageCount)
        {
            for (SpotShadowTile& tile : tiles)
            {
                tile.requested_size = std::ranges::find(requests, tile.light_identity,
                    &SpotShadowTileRequest::light_identity)->size;
            }
            return true;
        }
        if (smallest)
            break;
    }
    tiles.clear();
    return false;
}
} // namespace

bool fit_r5_spot_shadow_tiles(std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles) noexcept
{
    const bool kept = keep_spot_shadow_tiles(requests, tiles);
    const float scale = spot_shadow_tile_scale(tiles);
    if (kept && scale == 1.f)
        return true;
    std::vector<SpotShadowTile> repacked;
    const bool fits = repack_spot_shadow_tiles(requests, repacked);
    // Moving every map costs more than a few texels bring.
    if (!kept || spot_shadow_tile_scale(repacked) * .75f > scale)
        tiles = std::move(repacked);
    return kept || fits;
}

std::array<FrameLight, 6> r4_point_shadow_faces(const FrameLight& light) noexcept
{
    static constexpr std::array<std::array<float, 3>, 6> directions = {
        {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    static constexpr std::array<std::array<float, 3>, 6> rights = {
        {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}}};
    std::array<FrameLight, 6> faces;
    for (std::size_t index = 0; index != faces.size(); ++index)
    {
        FrameLight& face = faces[index];
        face = light;
        face.identity = light.identity * 8U + index + 1U;
        face.type = FrameLightType::OmniPart;
        face.cone = 1.5707963268f;
        std::ranges::copy(directions[index], face.direction);
        std::ranges::copy(rights[index], face.right);
    }
    return faces;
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

    // R4 widens the view for its shadow filter: 3.5 degrees for a spot.
    const float margin = light.type == FrameLightType::OmniPart ? .3f : .0610865f;
    const float tangent = std::tan((light.cone + margin) * .5f);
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
    result.pixel_width_per_metre = light.type == FrameLightType::OmniPart ?
        2.f * std::tan(light.cone * .5f) : result.width_per_metre;
    result.far_distance = far_plane;
    result.range = far_plane;
    return result;
}

float r5_read_share(const R5SpotProjection& projection, std::uint32_t size) noexcept
{
    // r5_local_shadow moves a pixel along its normal by up to 1.5 * sqrt(2) texels, beside
    // the axis and along it. The filter then reads up to two texels farther, and one more is
    // for rounding.
    const float texel = projection.width_per_metre / static_cast<float>(size);
    const float offset = 1.5f * std::numbers::sqrt2_v<float> * texel;
    if (offset >= .5f)
        return 1.f;
    return std::min(projection.pixel_width_per_metre / projection.width_per_metre *
        (1.f + offset) / (1.f - offset) + 6.f / static_cast<float>(size), 1.f);
}

float r5_caster_range(const R5SpotProjection& projection, std::uint32_t size) noexcept
{
    // Mirrors cs_cull_local. r5_local_shadow moves a pixel outward by up to 1.5 * sqrt(2)
    // texels. Two texels beside it, a caster at the same distance is up to 1.4 texels nearer
    // along the axis.
    return projection.far_distance * (1.f + 4.f * projection.width_per_metre / static_cast<float>(size));
}

bool r5_sphere_visible(const R5SpotProjection& projection,
    const std::array<float, 4>& sphere) noexcept
{
    if (sphere[3] < 0.f)
        return true;
    const float* const rows = projection.view_projection.data();
    const auto side = [&](std::size_t row, float sign) {
        // Only the part that the lights read counts.
        const float scale = row < 2 ? sign / projection.read_share : sign;
        std::array<float, 4> plane;
        for (std::size_t column = 0; column != 4; ++column)
            plane[column] = rows[12 + column] + scale * rows[row * 4 + column];
        return plane;
    };
    const auto distance = [&sphere](const std::array<float, 4>& plane) {
        return plane[0] * sphere[0] + plane[1] * sphere[1] + plane[2] * sphere[2] + plane[3];
    };
    float squared = 0.f;
    for (const std::size_t row : {0U, 1U, 3U})
    {
        const std::array<float, 4> plane = {
            rows[row * 4], rows[row * 4 + 1], rows[row * 4 + 2], rows[row * 4 + 3]};
        const float along = distance(plane);
        squared += along * along /
            (plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
    }
    if (std::sqrt(squared) > projection.range + sphere[3] + .02f)
        return false;
    for (const std::size_t row : {0U, 1U, 2U})
    {
        for (const float sign : {-1.f, 1.f})
        {
            const std::array<float, 4> plane = side(row, sign);
            const float beside = -distance(plane);
            // Twice the room that the shader gives to rounding, so that this test never
            // leaves out what the GPU would draw.
            if (beside > 0.f && beside > (sphere[3] + .02f) * std::sqrt(plane[0] * plane[0] +
                    plane[1] * plane[1] + plane[2] * plane[2]) + .002f)
                return false;
        }
    }
    return true;
}

namespace
{
// How far a vertex can be from where the other pose puts it. Stops early if that is more
// than "enough".
float pose_distance(std::span<const float, 16> world, std::span<const R5GpuSkinMatrix> bones,
    std::span<const float, 16> other_world, std::span<const R5GpuSkinMatrix> other_bones,
    float reach, float enough) noexcept
{
    // The columns of a bone in the world, relative to the place of the other pose, so that
    // small steps far from the origin of the level stay exact.
    const auto place = [&other_world](std::span<const float, 16> matrix, const R5GpuSkinMatrix& bone) {
        std::array<std::array<float, 3>, 4> columns = {};
        for (std::size_t column = 0; column != 4; ++column)
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                columns[column][axis] = matrix[axis] * bone.row0[column] +
                    matrix[4 + axis] * bone.row1[column] + matrix[8 + axis] * bone.row2[column];
                if (column == 3)
                    columns[column][axis] += matrix[12 + axis] - other_world[12 + axis];
            }
        }
        return columns;
    };
    constexpr R5GpuSkinMatrix still = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    float largest = 0.f;
    for (std::size_t index = 0; index != std::max<std::size_t>(bones.size(), 1); ++index)
    {
        const auto now = place(world, bones.empty() ? still : bones[index]);
        const auto then = place(other_world, bones.empty() ? still : other_bones[index]);
        std::array<float, 4> squares = {};
        for (std::size_t column = 0; column != 4; ++column)
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                const float difference = now[column][axis] - then[column][axis];
                squares[column] += difference * difference;
            }
        }
        largest = std::max(largest, std::sqrt(squares[3]) +
            reach * std::sqrt(squares[0] + squares[1] + squares[2]));
        if (!(largest <= enough))
            break;
    }
    return largest;
}
} // namespace

void R5CasterMotion::begin_frame(std::span<const R5CasterView> views)
{
    views_.assign(views.begin(), views.end());
    moving_.clear();
    ++frame_;
}

float R5CasterMotion::tolerance(const std::array<float, 4>& sphere) const noexcept
{
    float smallest = std::numeric_limits<float>::max();
    for (const R5CasterView& view : views_)
    {
        if (!r5_sphere_visible(view.projection, sphere))
            continue;
        // The nearest point of the object moves farthest in the map.
        const float distance = std::hypot(sphere[0] - view.light[0],
            sphere[1] - view.light[1], sphere[2] - view.light[2]) - std::max(sphere[3], 0.f);
        smallest = std::min(smallest, Tolerance * std::max(distance, .1f) *
            view.projection.width_per_metre / static_cast<float>(std::max(view.size, 1U)));
    }
    return smallest;
}

void R5CasterMotion::add(std::uint64_t key, const std::array<float, 4>& sphere,
    std::span<const float, 16> world, std::span<const R5GpuSkinMatrix> bones, float reach,
    std::size_t draw)
{
    // An object can have the same mesh twice.
    auto place = entries_.try_emplace(key);
    while (!place.second && place.first->second.frame == frame_)
        place = entries_.try_emplace(++key);
    const auto& [found, added] = place;
    Entry& entry = found->second;
    entry.frame = frame_;
    float distance = -1.f;
    if (!added && entry.bones.size() == bones.size())
    {
        if (std::ranges::equal(world, entry.world) && std::ranges::equal(bones, entry.bones))
            return;
        const float enough = std::min(tolerance(entry.sphere), tolerance(sphere));
        distance = pose_distance(world, bones, entry.world, entry.bones, reach, enough);
        if (distance <= enough)
            return;
    }
    if (!added)
        moving_.push_back({entry.sphere, draw, distance});
    moving_.push_back({sphere, draw, distance});
    entry.sphere = sphere;
    std::ranges::copy(world, entry.world.begin());
    entry.bones.assign(bones.begin(), bones.end());
}

std::span<const R5MovingCaster> R5CasterMotion::finish()
{
    std::erase_if(entries_, [this](const auto& entry) {
        if (entry.second.frame == frame_)
            return false;
        moving_.push_back({entry.second.sphere});
        return true;
    });
    return moving_;
}

void R5CasterMotion::clear() noexcept
{
    entries_.clear();
    moving_.clear();
}

float r5_sway_turn(R5SwayingShadows rate, float amplitude, float seconds) noexcept
{
    if (rate != R5SwayingShadows::WhenTheyMoved)
        return rate == R5SwayingShadows::EveryFrame ? 1.f : .5f;
    // The largest slope of r5_tree_cyclic, whose phase takes 2 pi seconds.
    constexpr float speed = 4.f / 3.14159265f;
    constexpr float height = 4.f;
    constexpr float step = .05f;
    return std::min(speed * amplitude * height * seconds / step, .5f);
}

void R5ShadowMapCache::begin_frame(std::uint64_t drawn_frames, float sway_turn) noexcept
{
    if (drawn_frames == drawn_frames_)
        current_.clear();
    drawn_frames_ = drawn_frames;
    last_sway_phase_ = sway_phase_;
    sway_phase_ += sway_turn;
    previous_.swap(current_);
    current_.clear();
    used_states_.reset();
    for (const auto& [identity, entry] : previous_)
        used_states_.set(entry.state_index);
    previous_ranges_.swap(current_ranges_);
    current_ranges_.clear();
}

float R5ShadowMapCache::stable_range(std::uint64_t light_identity, float range)
{
    const auto found = previous_ranges_.find(light_identity);
    const float kept = found != previous_ranges_.end() ? found->second : 0.f;
    const float result = kept >= range && kept <= range * 1.5f ? kept : range * 1.1f;
    current_ranges_.insert_or_assign(light_identity, result);
    return result;
}

const char* R5ShadowMapCache::level_outdated(const SpotShadowTile& tile,
    const R5SpotProjection& projection) const
{
    const auto found = previous_.find(tile.light_identity);
    return found == previous_.end() ? "new" :
        found->second.tile != tile ? "new place or size" :
        found->second.view_projection != projection.view_projection ? "the light changed" :
        found->second.age >= MaximumAge ? "old" : nullptr;
}

const char* R5ShadowMapCache::redraw(const SpotShadowTile& tile,
    const R5SpotProjection& projection, Motion motion)
{
    const auto found = previous_.find(tile.light_identity);
    const bool known = found != previous_.end();
    const bool moving = motion == Motion::Objects;
    Entry entry = {tile, projection.view_projection, moving};
    if (known)
        entry.state_index = found->second.state_index;
    else
    {
        while (entry.state_index + 1 < used_states_.size() && used_states_.test(entry.state_index))
            ++entry.state_index;
        used_states_.set(entry.state_index);
    }
    // The golden ratio spreads any number of maps evenly over the time.
    const double place = entry.state_index * .6180339887;
    const bool turn = std::floor(sway_phase_ + place) != std::floor(last_sway_phase_ + place);
    const char* const level = level_outdated(tile, projection);
    if (!level)
        entry.age = found->second.age + 1;
    else if (!known)
    {
        // Lights that appear together must not grow old together.
        entry.age = static_cast<std::uint32_t>(tile.light_identity % MaximumAge);
    }
    current_.insert_or_assign(tile.light_identity, entry);
    return level ? level : moving ? "something moves" :
        found->second.moving ? "something moved in the last frame" :
        motion == Motion::Trees && turn ? "trees sway" : nullptr;
}

std::uint32_t R5ShadowMapCache::state_index(std::uint64_t light_identity) const
{
    const auto found = current_.find(light_identity);
    return found == current_.end() ? 0 : found->second.state_index;
}


void R5ShadowMapCache::clear() noexcept
{
    previous_.clear();
    current_.clear();
    previous_ranges_.clear();
    current_ranges_.clear();
}

R5GpuLocalShadowRecord r5_local_shadow_record(
    const R5SpotProjection& projection, const SpotShadowTile* tile,
    std::uint32_t redraw, std::uint32_t state_index) noexcept
{
    R5GpuLocalShadowRecord record;
    record.state_index = state_index;
    record.redraw = tile ? redraw : 0U;
    record.view_projection = projection.view_projection;
    record.far_distance = projection.far_distance;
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
    record.read_share = projection.read_share;
    return record;
}
} // namespace xray::render::r5
