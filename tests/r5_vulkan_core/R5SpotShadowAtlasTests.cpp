#include "R5SpotShadowAtlas.h"

// Release defines NDEBUG, which would remove every check below.
#undef NDEBUG
#include <cassert>
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <vector>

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

    // The view of the light above sees +x only.
    light.type = FrameLightType::Spot;
    const R5SpotProjection view = r4_spot_projection(light);
    assert(r5_sphere_visible(view, {5.f, 0.f, 0.f, .5f}));
    assert(!r5_sphere_visible(view, {-5.f, 0.f, 0.f, .5f}));
    assert(!r5_sphere_visible(view, {5.f, 9.f, 0.f, .5f}));
    assert(!r5_sphere_visible(view, {20.f, 0.f, 0.f, .5f}));
    assert(r5_sphere_visible(view, {-5.f, 0.f, 0.f, -1.f}));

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
    assert(redraw(true) && redraw(true) && redraw(false) && !redraw(false));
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
    assert(frames <= R5ShadowMapCache::MaximumAge);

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
        for (const int count : drawn_maps)
            assert(count >= 49 && count <= 51);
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
        assert(rate == EveryFrame ? drawings == 40 : drawings == 20 || drawings == 21);
    }
    for (int frame = 0; frame != 3; ++frame)
    {
        cache.begin_frame(++drawn, .001f);
        assert(cache.redraw({500, 0, 0, 0, 512}, view, Motion::Objects));
    }

    // A lamp model that hangs still keeps its pose, and one bone changes it.
    std::array<float, 16> world = {};
    std::array<R5GpuSkinMatrix, 2> bones = {};
    const std::uint64_t pose = r5_caster_pose(world, bones);
    assert(r5_caster_pose(world, bones) == pose);
    bones[1].row2[3] = 1e-6f;
    assert(r5_caster_pose(world, bones) != pose);
    bones[1] = {};
    world[12] = 1e-6f;
    assert(r5_caster_pose(world, bones) != pose);
    assert(r5_caster_pose(world, {}) != pose);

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
