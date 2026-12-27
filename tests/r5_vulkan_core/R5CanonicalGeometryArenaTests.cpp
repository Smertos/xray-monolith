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
    R5CanonicalGeometryArenaReservation first;
    R5CanonicalGeometryArenaReservation second;

    require(layout.reserve(96, 12, first), "first geometry reservation failed");
    require(layout.reserve(48, 12, second), "second geometry reservation failed");

    require(layout.chunks().size() == 1, "small geometry must use one chunk");
    require(layout.chunks()[0] == R5CanonicalGeometryArenaChunk{1024, false},
        "regular chunk description changed");
    require(first.vertices == R5CanonicalGeometryArenaRange{0, 0, 96},
        "first vertex range changed");
    require(first.indices == R5CanonicalGeometryArenaRange{0, 96, 12},
        "first index range changed");
    require(second.vertices == R5CanonicalGeometryArenaRange{0, 112, 48},
        "second vertex range must preserve 16-byte alignment");
    require(second.indices == R5CanonicalGeometryArenaRange{0, 160, 12},
        "second index range changed");
}

void a_range_never_crosses_a_regular_chunk_boundary()
{
    R5CanonicalGeometryArenaLayout layout(256);
    R5CanonicalGeometryArenaReservation first;
    R5CanonicalGeometryArenaReservation second;

    require(layout.reserve(192, 32, first), "first boundary reservation failed");
    require(layout.reserve(64, 16, second), "second boundary reservation failed");

    require(layout.chunks().size() == 2, "boundary crossing must allocate a chunk");
    require(second.vertices.chunk == 1 && second.vertices.offset == 0,
        "vertex range crossed a chunk boundary");
    require(second.indices.chunk == 1 && second.indices.offset == 64,
        "index range must follow the vertex range in the new chunk");
}

void an_oversize_range_gets_one_dedicated_chunk()
{
    R5CanonicalGeometryArenaLayout layout(256);
    R5CanonicalGeometryArenaReservation reservation;

    require(layout.reserve(300, 12, reservation), "oversize reservation failed");

    require(layout.chunks().size() == 2,
        "oversize vertices and regular indices need two chunks");
    require(layout.chunks()[0] == R5CanonicalGeometryArenaChunk{304, true},
        "oversize chunk must align the requested size");
    require(reservation.vertices == R5CanonicalGeometryArenaRange{0, 0, 300},
        "oversize vertex range changed");
    require(layout.chunks()[1] == R5CanonicalGeometryArenaChunk{256, false},
        "indices need one regular chunk");
    require(reservation.indices == R5CanonicalGeometryArenaRange{1, 0, 12},
        "oversize reservation index range changed");
    require(layout.statistics().oversize_chunk_count == 1,
        "oversize chunk statistics changed");
    require(layout.statistics().chunk_count == 2,
        "arena chunk statistics changed");
}

void repeated_levels_reuse_released_chunks()
{
    R5CanonicalGeometryArenaLayout layout(256);
    R5CanonicalGeometryArenaReservation persistent;
    require(layout.reserve(32, 16, persistent), "persistent reservation failed");
    std::uint64_t baseline = 0;
    for (int level = 0; level != 4; ++level)
    {
        R5CanonicalGeometryArenaReservation small;
        R5CanonicalGeometryArenaReservation oversize;
        require(layout.reserve(192, 32, small) && layout.reserve(600, 32, oversize),
            "level reservation failed");
        for (const R5CanonicalGeometryArenaRange& range :
            {small.vertices, small.indices, oversize.vertices, oversize.indices})
        {
            require(range.chunk != persistent.vertices.chunk || level == 0,
                "released space of a live chunk was reused");
            layout.release_range(range.chunk);
        }
        const auto statistics = layout.statistics();
        if (level == 0)
            baseline = statistics.allocated_bytes;
        require(statistics.allocated_bytes == baseline && statistics.chunk_count == 1,
            "a level unload left geometry chunks behind");
        require(layout.chunks().size() <= 4, "chunk indices were not reused");
    }
    require(layout.chunks()[persistent.vertices.chunk].size == 256,
        "a chunk with a live mesh was released");
    require(!layout.release_range(persistent.vertices.chunk) &&
            layout.release_range(persistent.indices.chunk) &&
            !layout.release_range(persistent.indices.chunk),
        "only the last live range may free its chunk, and only once");
    require(layout.statistics() == R5CanonicalGeometryArenaStatistics{},
        "an empty arena still reports memory");
}
} // namespace r5_canonical_geometry_arena_tests

int R5CanonicalGeometryArenaTests(int, char**)
{
    using namespace r5_canonical_geometry_arena_tests;

    small_geometry_packs_into_one_regular_chunk();
    a_range_never_crosses_a_regular_chunk_boundary();
    an_oversize_range_gets_one_dedicated_chunk();
    repeated_levels_reuse_released_chunks();
    return EXIT_SUCCESS;
}
