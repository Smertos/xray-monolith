#include "R5SpotShadowAtlas.h"

// Release defines NDEBUG, which would remove every check below.
#undef NDEBUG
#include <cassert>
#include <array>
#include <cmath>
#include <vector>

using namespace xray::render::r5;

int main()
{
    SpotShadowSizeInput size_input;
    size_input.light_position[2] = 8.f;
    size_input.light_direction[1] = 0.f;
    size_input.light_direction[2] = 1.f;
    size_input.color[0] = 2.f;
    size_input.color[1] = 1.f;
    size_input.color[2] = .5f;
    size_input.range = 16.f;
    size_input.cone = 1.0f;
    const SpotShadowSizeSettings settings = {
        .quality = 1.f,
        .minimum = 256,
        .maximum = 1536,
    };
    const std::uint32_t computed =
        r4_spot_shadow_size(size_input, settings, 1536);
    assert(computed >= settings.minimum &&
        computed <= settings.maximum);
    assert(r4_spot_shadow_size(
        size_input, settings, computed + 1) == computed + 1);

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
    return 0;
}
