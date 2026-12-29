#include "R5RainMaps.h"

#undef NDEBUG
#include <bit>
#include <cassert>
#include <cmath>

int R5RainMapsTests(int, char**)
{
    using namespace xray::render::r5;
    constexpr float Extent = R5WetMap::CellExtent;
    constexpr int AllCells = R5WetMap::Cells * R5WetMap::Cells;
    std::uint64_t drawn = 0;

    // One cell in each frame, the nearest first, until all are there.
    R5WetMap map;
    float last_distance = 0.f;
    for (int frame = 0; frame != AllCells; ++frame)
    {
        const auto cell = map.advance(-30.f, 1000.f, ++drawn);
        assert(cell);
        const float distance = std::hypot(
            (cell->x + .5f) * Extent + 30.f, (cell->z + .5f) * Extent - 1000.f);
        assert(distance >= last_distance - 1e-3f);
        last_distance = distance;
        assert(std::popcount(map.valid_places()) == frame + 1);
    }
    // Then only the turn of the oldest one.
    int again = 0;
    for (std::uint32_t frame = 0; frame != AllCells * R5WetMap::RefreshInterval; ++frame)
        again += map.advance(-30.f, 1000.f, ++drawn).has_value();
    assert(again == AllCells);
    assert(map.valid_places() == 0xffffU);

    // The map reaches 30 m to each side of a camera that walks, and it draws each strip
    // once.
    map.clear();
    int cells = 0;
    constexpr int Steps = 20'000;
    for (int step = 0; step != Steps; ++step)
    {
        const float x = -500.f + .05f * step;
        cells += map.advance(x, 7.f, ++drawn).has_value();
        const float first = map.first().x * Extent;
        assert(x - first >= 30.f - 1e-2f && first + R5WetMap::Cells * Extent - x >= 30.f - 1e-2f);
        assert(step < AllCells || std::popcount(map.valid_places()) >= AllCells - 4);
    }
    // 1,000 m, and the refresh.
    assert(cells <= AllCells + 4 * (1000 / 24 + 1) + Steps / 16);
    // A step to and fro at any place costs nothing more.
    for (float place = 0.f; place < 2.f * Extent; place += .7f)
    {
        map.clear();
        for (int frame = 0; frame != AllCells + 4; ++frame)
            map.advance(place + (frame % 2) * .5f, 0.f, ++drawn);
        int extra = 0;
        for (int frame = 0; frame != 160; ++frame)
            extra += map.advance(place + (frame % 2) * .5f, 0.f, ++drawn).has_value();
        assert(extra <= 160 / 16 + 1);
    }

    // The cell of a lost frame comes again.
    map.clear();
    const auto lost = map.advance(0.f, 0.f, ++drawn);
    assert(lost && map.advance(0.f, 0.f, drawn) == lost);
    assert(map.advance(0.f, 0.f, ++drawn) != lost);

    // Far away, nothing of the old place is valid.
    for (int frame = 0; frame != AllCells; ++frame)
        map.advance(0.f, 0.f, ++drawn);
    map.advance(5'000.f, 0.f, ++drawn);
    assert(std::popcount(map.valid_places()) == 1);

    R5DropMap drops;
    const std::array<float, 3> down = {0.f, -1.f, 0.f};
    const auto tilted = [](float degrees) {
        const float angle = degrees * .0174533f;
        return std::array<float, 3>{std::sin(angle), -std::cos(angle), 0.f};
    };
    assert(drops.advance({0.f, 0.f, 0.f}, down, ++drawn));
    assert(!drops.advance({3.f, 2.f, 0.f}, tilted(4.f), ++drawn));
    assert(drops.advance({5.f, 0.f, 0.f}, down, ++drawn));
    assert(!drops.advance({5.f, 0.f, 0.f}, down, ++drawn));
    assert(drops.advance({5.f, 0.f, 0.f}, tilted(6.f), ++drawn));
    // Lost, so once more.
    assert(drops.advance({5.f, 0.f, 0.f}, tilted(6.f), drawn));
    std::uint32_t kept = 0;
    while (!drops.advance({5.f, 0.f, 0.f}, tilted(6.f), ++drawn))
        ++kept;
    assert(kept == R5DropMap::MaximumAge - 1);
    return 0;
}
