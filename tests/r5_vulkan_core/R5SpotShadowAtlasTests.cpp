#include "R5SpotShadowAtlas.h"

// Release defines NDEBUG, which would remove every check below.
#undef NDEBUG
#include <cassert>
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
    return 0;
}
