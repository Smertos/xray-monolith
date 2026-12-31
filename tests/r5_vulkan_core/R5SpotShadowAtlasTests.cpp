#include "R5SpotShadowAtlas.h"

// Release defines NDEBUG, which would remove every check below.
#undef NDEBUG
#include <cassert>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <random>
#include <span>
#include <string_view>
#include <vector>

namespace
{
using Matrix = std::array<float, 16>;
using Vector = std::array<float, 3>;

// Turned by an angle around an axis, and at a place, as the engine lays out a matrix.
Matrix pose_matrix(const Vector& axis, float angle, const Vector& place)
{
    const float sine = std::sin(angle), cosine = std::cos(angle), rest = 1.f - cosine;
    const auto [x, y, z] = axis;
    return {cosine + x * x * rest, x * y * rest + z * sine, x * z * rest - y * sine, 0.f,
        x * y * rest - z * sine, cosine + y * y * rest, y * z * rest + x * sine, 0.f,
        x * z * rest + y * sine, y * z * rest - x * sine, cosine + z * z * rest, 0.f,
        place[0], place[1], place[2], 1.f};
}

// Where a view of a lamp shows a point of the object, in texels.
std::array<double, 2> texel(const xray::render::r5::R5CasterView& view, const Matrix& world,
    const Vector& point)
{
    std::array<double, 4> moved = {0, 0, 0, 1}, clip = {};
    for (std::size_t axis = 0; axis != 3; ++axis)
        moved[axis] = double{world[axis]} * point[0] + double{world[4 + axis]} * point[1] +
            double{world[8 + axis]} * point[2] + world[12 + axis];
    for (std::size_t row = 0; row != 4; ++row)
    {
        for (std::size_t column = 0; column != 4; ++column)
            clip[row] += double{view.projection.view_projection[row * 4 + column]} * moved[column];
    }
    return {clip[0] / clip[3] * .5 * view.size, clip[1] / clip[3] * .5 * view.size};
}

void caster_motion_tests()
{
    using namespace xray::render::r5;
    // A lamp in the cellar of the trader, 250 metres from the origin of the level.
    FrameLight light;
    light.identity = 1;
    light.type = FrameLightType::Point;
    const Vector lamp = {-247.752f, -21.5708f, -134.465f};
    std::ranges::copy(lamp, light.position);
    light.range = 4.f;
    std::vector<R5CasterView> views;
    for (const FrameLight& face : r4_point_shadow_faces(light))
        views.push_back({r4_spot_projection(face), lamp, 640});

    R5CasterMotion motion;
    constexpr float Reach = .7f;
    const auto sphere = [](const Matrix& world) {
        return std::array<float, 4>{world[12], world[13], world[14], Reach};
    };
    // How many places a frame reports for one object.
    const auto frame = [&](std::uint64_t key, const Matrix& world,
                           std::span<const R5GpuSkinMatrix> bones = {}) {
        motion.begin_frame(views);
        motion.add(key, sphere(world), world, bones, Reach, 7);
        return motion.finish().size();
    };

    // A rifle on a shelf that the physics keep awake: InterpolateGlobalTransform mixes two
    // equal steps with another share in each frame, and rounds in another way.
    const Vector shelf = {lamp[0] + 1.5f, lamp[1] - .3f, lamp[2] + .2f};
    const auto awake = [&](float share, float tremble) {
        Vector place = shelf;
        for (float& value : place)
            value = value * (1.f - share) + (value + tremble) * share;
        const float turned = .7f * (1.f - share) + .7f * share;
        return pose_matrix({0.f, 1.f, 0.f}, turned + tremble, place);
    };
    assert(frame(1, awake(0.f, 0.f)) == 1);
    int different = 0;
    for (int index = 0; index != 400; ++index)
    {
        const float share = std::fmod(static_cast<float>(index) * .6180339f, 1.f);
        const float tremble = 2e-5f * std::sin(static_cast<float>(index));
        const Matrix world = awake(share, index < 200 ? 0.f : tremble);
        different += world != awake(0.f, 0.f);
        assert(frame(1, world) == 0);
    }
    // The hash of the bits, which this replaces, took each of these for a movement.
    assert(different > 100);

    // A millimetre shows. The object is reported where it was and where it is.
    Matrix world = awake(0.f, 0.f);
    world[13] += .001f;
    assert(frame(1, world) == 2);
    assert(motion.finish()[1].draw == 7 && motion.finish()[1].distance > .0002f);
    assert(frame(1, world) == 0);
    // Slow movements add up.
    int reports = 0;
    for (int index = 0; index != 1000; ++index)
    {
        world[13] += 2e-5f;
        reports += frame(1, world) != 0;
    }
    assert(reports >= 20 && reports <= 120);
    // An object that leaves is reported once, and so is one that comes.
    motion.begin_frame(views);
    assert(motion.finish().size() == 1 && motion.finish()[0].draw > 1000);
    motion.begin_frame(views);
    assert(motion.finish().empty());
    assert(frame(1, world) == 1 && frame(2, world) == 2);

    // One bone of a skeleton is enough. Twins with one key do not hide each other.
    std::array<R5GpuSkinMatrix, 2> bones;
    bones.fill({{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}});
    motion.clear();
    assert(frame(3, world, bones) == 1 && frame(3, world, bones) == 0);
    bones[1].row2[3] = 1e-6f;
    assert(frame(3, world, bones) == 0);
    bones[1].row2[3] = .002f;
    assert(frame(3, world, bones) == 2);
    assert(frame(3, world, std::span(bones).first(1)) == 2);
    for (const bool moves : {false, false, true})
    {
        Matrix other = world;
        other[12] += moves ? .01f : 0.f;
        motion.begin_frame(views);
        motion.add(4, sphere(world), world, {}, Reach, 1);
        motion.add(4, sphere(other), other, {}, Reach, 2);
        const auto moving = motion.finish();
        assert(!moves || (moving.size() == 2 && moving[0].draw == 2));
    }
    motion.begin_frame(views);
    assert(motion.finish().size() == 2);

    // What is not reported moves no point of the object by half a texel in any map, and
    // by a quarter of one in the middle of a map.
    unsigned seed = 1;
    const auto random = [&seed] {
        seed = seed * 1664525U + 1013904223U;
        return static_cast<float>(seed >> 8U) / 8388608.f - 1.f;
    };
    double farthest = 0.;
    int kept = 0;
    for (int index = 0; index != 20000; ++index)
    {
        const float away = 1.f + 1.5f * std::abs(random());
        Vector place = {lamp[0] + away * random(), lamp[1] + away * random(), lamp[2] + away * random()};
        const Matrix before = pose_matrix({0.f, 0.f, 1.f}, random(), place);
        const float step = std::pow(10.f, -4.f + 1.5f * random());
        for (float& value : place)
            value += step * random();
        Matrix after = before;
        std::copy_n(place.begin(), 3, after.begin() + 12);
        for (std::size_t row = 0; row != 3; ++row)
            after[row] += step * random() * .5f;
        motion.clear();
        frame(1, before);
        if (frame(1, after) != 0)
            continue;
        ++kept;
        for (const R5CasterView& view : views)
        {
            for (int corner = 0; corner != 8; ++corner)
            {
                const float edge = Reach / 1.7320508f;
                const Vector point = {corner & 1 ? edge : -edge, corner & 2 ? edge : -edge,
                    corner & 4 ? edge : -edge};
                const auto from = texel(view, before, point), to = texel(view, after, point);
                if (std::max({std::abs(from[0]), std::abs(from[1])}) > .5 * view.size ||
                    !r5_sphere_visible(view.projection, {before[12], before[13], before[14], 0.f}))
                    continue;
                farthest = std::max(farthest, std::hypot(to[0] - from[0], to[1] - from[1]));
            }
        }
    }
    assert(kept > 1000 && farthest < .5);
}
} // namespace

int R5SpotShadowAtlasTests(int, char**)
{
    using namespace xray::render::r5;

    FrameLight sized;
    sized.type = FrameLightType::Spot;
    sized.position[2] = 8.f;
    sized.direction[1] = 0.f;
    sized.direction[2] = 1.f;
    sized.color[0] = 2.f;
    sized.color[1] = 1.f;
    sized.color[2] = .5f;
    sized.range = 16.f;
    sized.cone = 1.0f;
    const float camera[3] = {};
    const SpotShadowSizeSettings settings = {
        .quality = 1.f,
        .minimum = 256,
        .maximum = 1536,
    };
    const std::uint32_t computed =
        r4_spot_shadow_size(sized, camera, settings, 1536);
    assert(computed >= settings.minimum &&
        computed <= settings.maximum);
    assert(r4_spot_shadow_size(
        sized, camera, settings, computed + 1) == computed + 1);

    const std::vector<SpotShadowTileRequest> requests = {
        {1, 512}, {2, 1536}, {3, 512}, {4, 512}, {5, 512}};
    std::vector<SpotShadowTile> tiles;
    std::uint32_t page_count = 0;
    assert(pack_r4_spot_shadow_tiles(
        requests, tiles, page_count));
    assert(page_count == 1);
    assert(tiles.size() == requests.size());
    assert(tiles[0].light_identity == 2 &&
        tiles[0].x == 0 && tiles[0].y == 0);
    assert(tiles[1].x == 1536 && tiles[1].y == 0);
    assert(tiles[2].x == 0 && tiles[2].y == 1536);
    assert(tiles[3].x == 1536 && tiles[3].y == 512);
    assert(tiles[4].x == 512 && tiles[4].y == 1536);

    const std::vector<SpotShadowTileRequest> page_requests = {
        {7, 1536}, {8, 1536}, {9, 512}};
    assert(pack_r4_spot_shadow_tiles(
        page_requests, tiles, page_count));
    assert(page_count == 2);
    assert(tiles[0].page == 0);
    assert(tiles[1].page == 1);
    assert(tiles[2].page == 0);

    const SpotShadowTileRequest invalid = {0, 512};
    assert(!pack_r4_spot_shadow_tiles(
        std::span(&invalid, 1), tiles, page_count));

    // Sixty-four large maps share the pages at a common smaller size.
    std::vector<SpotShadowTileRequest> crowd;
    for (std::uint64_t light = 1; light <= 64; ++light)
        crowd.push_back({light, light == 1 ? 1024U : 512U});
    assert(fit_r5_spot_shadow_tiles(crowd, tiles));
    assert(tiles.size() == crowd.size());
    std::uint64_t texels = 0;
    for (const SpotShadowTile& tile : tiles)
    {
        assert(tile.page < R5SpotShadowPageCount);
        assert(tile.size >= R5SpotShadowSmallestSize);
        texels += std::uint64_t{tile.size} * tile.size;
        for (const SpotShadowTile& other : tiles)
        {
            assert(&tile == &other || tile.page != other.page ||
                tile.x + tile.size <= other.x || other.x + other.size <= tile.x ||
                tile.y + tile.size <= other.y || other.y + other.size <= tile.y);
        }
    }
    assert(tiles[0].light_identity == 1 && tiles[0].size > tiles[1].size);
    // The pages hold eight million texels; the maps must not shrink much more
    // than that forces them to.
    assert(texels > 4'000'000);
    assert(fit_r5_spot_shadow_tiles(requests, tiles) && tiles[0].size == 1536);
    crowd[0].size = R5SpotShadowAtlasExtent + 1;
    assert(!fit_r5_spot_shadow_tiles(crowd, tiles) && tiles.empty());
    crowd.resize(4096, {1, 1024});
    assert(!fit_r5_spot_shadow_tiles(crowd, tiles) && tiles.empty());

    // A light that looks along +x, with +z on its right.
    FrameLight light;
    light.type = FrameLightType::Spot;
    light.position[0] = 1.f;
    light.direction[0] = 1.f;
    light.direction[1] = 0.f;
    light.right[2] = -1.f;
    light.cone = 1.f;
    light.range = 10.f;
    const R5SpotProjection projection = r4_spot_projection(light);
    const auto project = [&projection](float x, float y, float z) {
        std::array<float, 4> clip;
        for (std::size_t row = 0; row != 4; ++row)
        {
            const float* values = &projection.view_projection[row * 4];
            clip[row] = values[0] * x + values[1] * y + values[2] * z + values[3];
        }
        return clip;
    };
    const float edge = 4.f * std::tan((1.f + .0610865f) / 2.f);
    const std::array<float, 4> corner = project(5.f, edge, -edge);
    assert(std::abs(corner[3] - 4.f) < 1e-4f);
    assert(std::abs(corner[0] / corner[3] - 1.f) < 1e-4f);
    assert(std::abs(corner[1] / corner[3] - 1.f) < 1e-4f);
    const std::array<float, 4> closest = project(1.1f, 0.f, 0.f);
    assert(std::abs(closest[2]) < 1e-4f);
    const std::array<float, 4> farthest = project(11.f, 0.f, 0.f);
    assert(std::abs(farthest[2] / farthest[3] - 1.f) < 1e-3f);

    // Each face of a point light looks along its axis, with y up on the sides.
    light.identity = 5;
    light.type = FrameLightType::Point;
    light.shadow = true;
    const std::array<FrameLight, 6> faces = r4_point_shadow_faces(light);
    for (std::size_t face = 0; face != faces.size(); ++face)
    {
        assert(faces[face].identity == 41 + face);
        assert(faces[face].type == FrameLightType::OmniPart && faces[face].shadow);
        const R5SpotProjection view = r4_spot_projection(faces[face]);
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            const float expected = axis != face / 2 ? 0.f : face % 2 == 0 ? 1.f : -1.f;
            assert(view.axis[axis] == expected);
        }
        assert(face == 2 || face == 3 || view.view_projection[5] > .5f);
        // 90 degrees and the margin of 0.3.
        assert(std::abs(view.width_per_metre - 2.f * std::tan(.9353981f)) < 1e-4f);
    }

    // No texel that the lights read lies outside the share: r5_local_shadow and its filter,
    // for pixels at the border of a face, where the offset leads farthest out.
    std::mt19937 random(5);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    for (const std::uint32_t size : {128U, 200U, 256U, 512U, 1536U})
    {
        FrameLight face = faces[4];
        std::ranges::fill(face.position, 0.f);
        R5SpotProjection wide = r4_spot_projection(face);
        const float share = r5_read_share(wide, size);
        assert(share > .737f && share < .86f);
        float farthest = 0.f;
        for (int pixel = 0; pixel != 200'000; ++pixel)
        {
            const float distance = between(.05f, 8.f);
            const std::array<float, 3> place = {distance * (pixel % 2 == 0 ? 1.f : between(-1.f, 1.f)),
                distance * (pixel % 3 == 0 ? 1.f : between(-1.f, 1.f)), distance};
            std::array<float, 3> normal = {between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f)};
            const float length = std::hypot(normal[0], normal[1], normal[2]);
            const float away = std::hypot(place[0], place[1], place[2]);
            for (float& axis : normal)
                axis /= length;
            if (normal[0] * place[0] + normal[1] * place[1] + normal[2] * place[2] >= 0.f)
                continue;
            const float texel = wide.width_per_metre / static_cast<float>(size) * distance;
            const float offset = 1.5f * std::numbers::sqrt2_v<float> * texel *
                std::sqrt(std::max(1.f - normal[2] * normal[2], 0.f));
            std::array<float, 3> moved;
            for (std::size_t axis = 0; axis != 3; ++axis)
                moved[axis] = place[axis] + normal[axis] * offset - place[axis] / away * .5f * texel;
            for (std::size_t axis = 0; axis != 2; ++axis)
            {
                const float position = (moved[axis] / moved[2] / wide.width_per_metre + .5f) *
                    static_cast<float>(size);
                // The filter reads half a texel to each side, and mixes two texels there.
                for (const float read : {std::floor(position - 1.f), std::floor(position) + 1.f})
                    farthest = std::max(farthest, std::abs((read + .5f) / static_cast<float>(size) * 2.f - 1.f));
            }
        }
        assert(farthest <= share);
        // The bound is not much too wide either.
        assert(farthest > share - 10.f / static_cast<float>(size));
        wide.read_share = share;
        assert(r5_sphere_visible(wide, {1.f, 0.f, 1.f, .01f}));
        assert(!r5_sphere_visible(wide, {1.3f, 0.f, 1.f, .01f}));
        wide.read_share = 1.f;
        assert(r5_sphere_visible(wide, {1.3f, 0.f, 1.f, .01f}));
        // In the corner of the view, but beyond the range of the light.
        const float range = r5_caster_range(wide, size);
        assert(range > wide.far_distance && range < wide.far_distance * 1.1f);
        wide.range = range;
        const float corner = range / std::sqrt(3.f);
        assert(r5_sphere_visible(wide, {corner - .1f, corner - .1f, corner - .1f, .01f}));
        assert(!r5_sphere_visible(wide, {corner + .1f, corner + .1f, corner + .1f, .01f}));
        assert(r5_sphere_visible(wide, {corner + .1f, corner + .1f, corner + .1f, .2f}));
    }

    // The view of the light above sees +x only.
    light.type = FrameLightType::Spot;
    const R5SpotProjection view = r4_spot_projection(light);
    assert(r5_read_share(view, 512) == 1.f);
    assert(r5_sphere_visible(view, {5.f, 0.f, 0.f, .5f}));
    assert(!r5_sphere_visible(view, {-5.f, 0.f, 0.f, .5f}));
    assert(!r5_sphere_visible(view, {5.f, 9.f, 0.f, .5f}));
    assert(!r5_sphere_visible(view, {20.f, 0.f, 0.f, .5f}));
    assert(r5_sphere_visible(view, {-5.f, 0.f, 0.f, -1.f}));

    // Views in all directions. A sphere with a point in the view and in the range of the light
    // is visible, and one that is clearly beside a side of the view or too far away is not.
    int inside = 0, beside = 0;
    for (int index = 0; index != 80'000; ++index)
    {
        FrameLight turned = light;
        float length = 0.f;
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            turned.position[axis] = between(-900.f, 900.f);
            turned.direction[axis] = between(-1.f, 1.f);
            length += turned.direction[axis] * turned.direction[axis];
        }
        for (float& axis : turned.direction)
            axis /= std::sqrt(length);
        turned.cone = between(.3f, 2.f);
        turned.range = between(3.f, 30.f);
        const R5SpotProjection seen = r4_spot_projection(turned);
        std::array<float, 4> sphere = {0.f, 0.f, 0.f, between(.05f, 6.f)};
        std::array<float, 3> point;
        float away = 0.f;
        std::array<float, 3> offset;
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            sphere[axis] = turned.position[axis] + between(-turned.range, turned.range);
            offset[axis] = between(-1.f, 1.f);
            away += offset[axis] * offset[axis];
        }
        const float radius = sphere[3] * between(0.f, 1.f) / std::sqrt(away);
        for (std::size_t axis = 0; axis != 3; ++axis)
            point[axis] = sphere[axis] + offset[axis] * radius;
        std::array<double, 4> clip = {}, center = {};
        for (std::size_t row = 0; row != 4; ++row)
        {
            const float* values = &seen.view_projection[row * 4];
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                clip[row] += double(values[axis]) * point[axis];
                center[row] += double(values[axis]) * sphere[axis];
            }
            clip[row] += values[3];
            center[row] += values[3];
        }
        const bool visible = r5_sphere_visible(seen, sphere);
        const auto distance = [&turned](const auto& place) {
            return std::hypot(double(place[0]) - turned.position[0],
                double(place[1]) - turned.position[1], double(place[2]) - turned.position[2]);
        };
        if (clip[3] > 0. && std::abs(clip[0]) < clip[3] && std::abs(clip[1]) < clip[3] &&
            clip[2] > 0. && clip[2] < clip[3] && distance(point) < turned.range)
        {
            ++inside;
            assert(visible);
        }
        // Across a side, one metre is this much of the clip space.
        const double slope = std::hypot(1., 2. / seen.width_per_metre);
        if (std::max(std::abs(center[0]), std::abs(center[1])) > center[3] + (sphere[3] + .1) * slope ||
            distance(sphere) > turned.range + sphere[3] + .1)
        {
            ++beside;
            assert(!visible);
        }
    }
    assert(inside > 3000 && beside > 10'000);

    // A map is drawn when it is new, changes, or shows something that moves,
    // and once more when that has left.
    R5ShadowMapCache cache;
    SpotShadowTile tile = {64, 0, 0, 0, 512};
    std::uint64_t drawn = 0;
    const auto redraw = [&](bool moving) {
        cache.begin_frame(++drawn);
        return cache.redraw(tile, view,
            moving ? R5ShadowMapCache::Motion::Objects : R5ShadowMapCache::Motion::None);
    };
    assert(redraw(false) && !redraw(false));
    assert(redraw(true) && !cache.level_outdated(tile, view) && redraw(true) && redraw(false) && !redraw(false));
    tile.x = 512;
    assert(redraw(false) && !redraw(false));
    light.position[1] = 1.f;
    cache.begin_frame(++drawn);
    assert(cache.redraw(tile, r4_spot_projection(light), R5ShadowMapCache::Motion::None));
    assert(redraw(false) && !redraw(false));
    // Another light may have used the tile in a frame without this one.
    cache.begin_frame(++drawn);
    assert(redraw(false));
    // A frame that the device did not draw leaves nothing to keep.
    assert(!redraw(false));
    cache.begin_frame(++drawn);
    assert(!cache.redraw(tile, view, R5ShadowMapCache::Motion::None));
    for (int frame = 0; frame != 3; ++frame)
    {
        cache.begin_frame(drawn);
        assert(cache.redraw(tile, view, R5ShadowMapCache::Motion::None));
    }
    assert(!redraw(false));
    std::uint32_t frames = 0;
    while (!redraw(false))
        ++frames;
    assert(frames <= R5ShadowMapCache::MaximumAge && cache.level_outdated(tile, view));
    // A map with a movement in each frame must not keep a wrong level for ever.
    for (int round = 0; round != 3; ++round)
    {
        for (frames = 1; redraw(true) && !cache.level_outdated(tile, view); ++frames)
            assert(frames <= R5ShadowMapCache::MaximumAge);
        assert(frames == R5ShadowMapCache::MaximumAge + 1);
    }

    // The GPU keeps a state for each map. It stays while the map stays, and a new map
    // must not take the one of a map that the last frame still had.
    cache.clear();
    const auto states = [&](std::initializer_list<std::uint64_t> lights) {
        std::vector<std::uint32_t> result;
        cache.begin_frame(++drawn);
        for (const std::uint64_t identity : lights)
        {
            cache.redraw({identity, 0, 0, 0, 512}, view, R5ShadowMapCache::Motion::None);
            result.push_back(cache.state_index(identity));
        }
        return result;
    };
    using States = std::vector<std::uint32_t>;
    assert((states({1, 2, 3}) == States{0, 1, 2}));
    assert((states({3, 1, 4}) == States{2, 0, 3}));
    assert((states({4, 5}) == States{3, 1}));
    for (std::uint32_t frame = 0; frame != 3; ++frame)
    {
        cache.begin_frame(++drawn);
        std::vector<bool> used(R5ShadowViewStates);
        for (std::uint64_t light_index = 0; light_index != R5GameplayMaxLocalShadows; ++light_index)
        {
            const std::uint64_t identity = 1000 * (frame + 1) + light_index;
            cache.redraw({identity, 0, 0, 0, 512}, view, R5ShadowMapCache::Motion::None);
            const std::uint32_t state = cache.state_index(identity);
            assert(state < used.size() && !used[state]);
            used[state] = true;
        }
    }

    // In a storm, every map with trees gets its turn in 0.16 seconds, and no frame draws
    // many of them. What else is a reason still counts at once.
    using Motion = R5ShadowMapCache::Motion;
    using enum R5SwayingShadows;
    assert(std::abs(.05f / r5_sway_turn(WhenTheyMoved, .06f, .05f) - .164f) < .002f);
    assert(r5_sway_turn(WhenTheyMoved, 0.f, .1f) == 0.f);
    // Never more often than the setting before it.
    assert(r5_sway_turn(WhenTheyMoved, .08f, .5f) == r5_sway_turn(EverySecondFrame, .08f, .5f));
    for (const float turn : {.31f, .1f, .013f})
    {
        cache.clear();
        constexpr std::uint64_t SwayingMaps = 20;
        std::array<int, SwayingMaps> drawn_maps = {};
        const auto frames = static_cast<int>(std::ceil(50.f / turn));
        for (int frame = 0; frame <= frames; ++frame)
        {
            int maps = 0;
            cache.begin_frame(++drawn, turn);
            for (std::uint64_t identity = 0; identity != SwayingMaps; ++identity)
            {
                const char* const reason =
                    cache.redraw({500 + identity, 0, 0, 0, 512}, view, Motion::Trees);
                assert(frame != 0 || reason);
                const bool sways = frame != 0 && reason && std::string_view(reason) == "trees sway";
                drawn_maps[identity] += sways;
                maps += sways;
            }
            assert(maps <= static_cast<int>(SwayingMaps * turn) + 2);
        }
        // Some turns fall on a frame that draws the map with its level anyway.
        for (const int count : drawn_maps)
            assert(count >= 45 && count <= 51);
    }
    // The first setting draws the map in each frame, and the second one in every other.
    for (const auto rate : {EveryFrame, EverySecondFrame})
    {
        cache.clear();
        int drawings = 0;
        for (int frame = 0; frame != 40; ++frame)
        {
            cache.begin_frame(++drawn, r5_sway_turn(rate, .03f, .01f));
            drawings += cache.redraw({500, 0, 0, 0, 512}, view, Motion::Trees) != nullptr;
        }
        assert(rate == EveryFrame ? drawings == 40 : drawings >= 20 && drawings <= 22);
    }
    for (int frame = 0; frame != 3; ++frame)
    {
        cache.begin_frame(++drawn, .001f);
        assert(cache.redraw({500, 0, 0, 0, 512}, view, Motion::Objects));
    }

    caster_motion_tests();

    // CZoneCampfire picks a new range within 0.25 m in each frame.
    for (const float range : {2.f, 6.f, 20.f})
    {
        std::uint32_t changes = 0;
        float last = 0.f;
        for (std::uint32_t frame = 0; frame != 200; ++frame)
        {
            const float actual =
                range + .25f * std::sin(static_cast<float>(frame) * 2.4f);
            cache.begin_frame(++drawn);
            const float stable = cache.stable_range(9, actual);
            assert(stable >= actual && stable <= actual * 1.5f);
            changes += stable != last ? 1U : 0U;
            last = stable;
        }
        assert(changes <= 3);
    }

    // Tiles stay in place when other maps leave, come, or change the order.
    std::vector<SpotShadowTileRequest> maps;
    for (std::uint32_t index = 0; index != 12; ++index)
        maps.push_back({index + 1U, 256U + 64U * (index % 4U)});
    tiles.clear();
    assert(fit_r5_spot_shadow_tiles(maps, tiles));
    const auto check_kept = [&] {
        const std::vector<SpotShadowTile> before = tiles;
        assert(fit_r5_spot_shadow_tiles(maps, tiles) && tiles.size() == maps.size());
        for (const SpotShadowTile& current : tiles)
        {
            const auto old = std::ranges::find(
                before, current.light_identity, &SpotShadowTile::light_identity);
            assert(old == before.end() || current.requested_size != old->requested_size || current == *old);
            for (const SpotShadowTile& other : tiles)
            {
                assert(&other == &current || other.page != current.page ||
                    other.x + other.size <= current.x || current.x + current.size <= other.x ||
                    other.y + other.size <= current.y || current.y + current.size <= other.y);
            }
        }
    };
    const SpotShadowTileRequest first = maps.front();
    maps.erase(maps.begin());
    check_kept();
    std::ranges::reverse(maps);
    maps.push_back(first);
    maps.push_back({40, 512});
    check_kept();
    maps[3].size = 300;
    check_kept();
    // Without room, all maps are packed again.
    maps.clear();
    for (std::uint32_t index = 0; index != 8; ++index)
        maps.push_back({index + 1U, 1024});
    assert(fit_r5_spot_shadow_tiles(maps, tiles) && tiles.size() == 8);

    // Shrunken tiles stay too, whatever the order, and new maps shrink with them.
    maps.clear();
    for (std::uint32_t index = 0; index != 64; ++index)
        maps.push_back({index + 1U, 512});
    assert(fit_r5_spot_shadow_tiles(maps, tiles));
    assert(tiles[0].size < tiles[0].requested_size);
    for (int frame = 0; frame != 3; ++frame)
    {
        std::ranges::rotate(maps, maps.begin() + 5);
        check_kept();
    }
    maps.pop_back();
    check_kept();
    maps.push_back({100, 512});
    const auto shrunken = tiles.front().size;
    check_kept();
    assert(tiles.back().light_identity == 100 && tiles.back().size == shrunken);
    // They grow back when most of the others are gone.
    maps.resize(4);
    assert(fit_r5_spot_shadow_tiles(maps, tiles));
    assert(std::ranges::all_of(tiles, [](const SpotShadowTile& tile) { return tile.size == 512; }));
    return 0;
}
