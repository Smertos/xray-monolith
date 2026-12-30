#include "R5CanonicalGeometryArena.h"

#include <cstdlib>
#include <iostream>

namespace r5_canonical_geometry_arena_tests
{
using namespace xray::render::r5;

void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void small_geometry_packs_into_one_regular_chunk()
{
    R5CanonicalGeometryArenaLayout layout(1024);
    R5CanonicalGeometryArenaRange first;
    R5CanonicalGeometryArenaRange second;

    require(layout.reserve(100, first), "first geometry reservation failed");
    require(layout.reserve(48, second), "second geometry reservation failed");

    require(layout.chunks().size() == 1, "small geometry must use one chunk");
    require(layout.chunks()[0] == R5CanonicalGeometryArenaChunk{1024, false},
        "regular chunk description changed");
    require(first == R5CanonicalGeometryArenaRange{0, 0, 100}, "first range changed");
    require(second == R5CanonicalGeometryArenaRange{0, 112, 48},
        "second range must preserve 16-byte alignment");
}

void a_range_never_crosses_a_regular_chunk_boundary()
{
    R5CanonicalGeometryArenaLayout layout(256);
    R5CanonicalGeometryArenaRange first;
    R5CanonicalGeometryArenaRange second;

    require(layout.reserve(224, first), "first boundary reservation failed");
    require(layout.reserve(64, second), "second boundary reservation failed");

    require(layout.chunks().size() == 2, "boundary crossing must allocate a chunk");
    require(second.chunk == 1 && second.offset == 0, "a range crossed a chunk boundary");
}

void an_oversize_range_gets_one_dedicated_chunk()
{
    R5CanonicalGeometryArenaLayout layout(256);
    R5CanonicalGeometryArenaRange range;

    require(layout.reserve(300, range), "oversize reservation failed");

    require(layout.chunks().size() == 1, "oversize vertices need one chunk");
    require(layout.chunks()[0] == R5CanonicalGeometryArenaChunk{304, true},
        "oversize chunk must align the requested size");
    require(range == R5CanonicalGeometryArenaRange{0, 0, 300}, "oversize range changed");
    require(layout.statistics().oversize_chunk_count == 1,
        "oversize chunk statistics changed");
}

void repeated_levels_reuse_released_chunks()
{
    R5CanonicalGeometryArenaLayout layout(256);
    R5CanonicalGeometryArenaRange persistent;
    require(layout.reserve(32, persistent), "persistent reservation failed");
    std::uint64_t baseline = 0;
    for (int level = 0; level != 4; ++level)
    {
        R5CanonicalGeometryArenaRange small;
        R5CanonicalGeometryArenaRange oversize;
        require(layout.reserve(240, small) && layout.reserve(600, oversize),
            "level reservation failed");
        for (const R5CanonicalGeometryArenaRange& range : {small, oversize})
        {
            require(range.chunk != persistent.chunk, "released space of a live chunk was reused");
            layout.release_range(range.chunk);
        }
        const auto statistics = layout.statistics();
        if (level == 0)
            baseline = statistics.allocated_bytes;
        require(statistics.allocated_bytes == baseline && statistics.chunk_count == 1,
            "a level unload left geometry chunks behind");
        require(layout.chunks().size() <= 4, "chunk indices were not reused");
    }
    require(layout.chunks()[persistent.chunk].size == 256,
        "a chunk with a live mesh was released");
    require(layout.release_range(persistent.chunk) && !layout.release_range(persistent.chunk),
        "the last live range must free its chunk, and only once");
    require(layout.statistics() == R5CanonicalGeometryArenaStatistics{},
        "an empty arena still reports memory");
}

void index_ranges_fill_gaps_before_the_buffer_grows()
{
    R5IndexRanges ranges;
    require(ranges.reserve(100, 0) == 0U && ranges.reserve(50, 150) == 100U &&
            ranges.reserve(20, 400) == 150U,
        "index ranges must follow each other");
    require(ranges.release(120), "an index inside a range must find it");
    require(ranges.reserve(40, 400) == 170U, "a range must not search gaps while there is room");
    require(ranges.reserve(50, 210) == 100U, "a gap of the same size must be filled");
    require(ranges.reserve(1, 210) == 210U && ranges.end() == 211U,
        "without a gap the ranges must grow");
    require(ranges.used() == 211U, "the used indices are counted wrongly");
    require(!ranges.reserve(0, 210) && !ranges.reserve(R5NoIndices - 211U, 210),
        "a range without indices, or beyond 32 bits, must fail");

    require(ranges.retain(30) && !ranges.release(99) && ranges.contains(0),
        "a shared range must stay for its other user");
    require(ranges.release(0) && !ranges.contains(0) && !ranges.release(0) && !ranges.retain(0),
        "a range must go with its last user, and only once");
    require(!ranges.contains(R5NoIndices), "no indices are in no range");
    require(ranges.reserve(60, 211) == 0U && ranges.reserve(40, 211) == 60U,
        "a large gap must serve several ranges");
}
} // namespace r5_canonical_geometry_arena_tests

int R5CanonicalGeometryArenaTests(int, char**)
{
    using namespace r5_canonical_geometry_arena_tests;

    small_geometry_packs_into_one_regular_chunk();
    a_range_never_crosses_a_regular_chunk_boundary();
    an_oversize_range_gets_one_dedicated_chunk();
    repeated_levels_reuse_released_chunks();
    index_ranges_fill_gaps_before_the_buffer_grows();
    return EXIT_SUCCESS;
}
