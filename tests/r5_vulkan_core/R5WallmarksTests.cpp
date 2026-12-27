#include "R5Wallmarks.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace r5_wallmarks_tests
{
using namespace xray::render::r5;
using Store = R5WallmarkStore<std::string, R5WallmarkVertex>;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

// A triangle in the xy plane whose normal is +z.
Store::Mark mark(std::string texture, float x, float start, float lifetime,
    std::size_t triangles = 1)
{
    Store::Mark result;
    result.texture = std::move(texture);
    result.center = {x, 0, 0};
    result.start_time = start;
    result.lifetime = lifetime;
    for (std::size_t index = 0; index != triangles; ++index)
    {
        result.vertices.push_back({{x, 0, 0}, {0, 0}});
        result.vertices.push_back({{x + 1, 0, 0}, {1, 0}});
        result.vertices.push_back({{x, 1, 0}, {0, 1}});
    }
    return result;
}

bool marks_age_and_expire()
{
    Store store(8, 100);
    store.add(mark("blood", 0, 10, 20));
    store.add(mark("bullet", 1, 10, R4InfiniteWallmark));
    const bool aged = r5_wallmark_age(store.marks()[0], 15) == .25f &&
        r5_wallmark_age(store.marks()[1], 1e6f) == 0.f;
    store.remove_expired(29);
    const bool kept = store.marks().size() == 2;
    store.remove_expired(30);
    return expect(aged, "age must grow from 0 to 1 over a finite lifetime") &&
        expect(kept && store.marks().size() == 1 && store.marks()[0].texture == "bullet",
            "only a mark at the end of its life must be removed");
}

bool a_similar_mark_is_replaced()
{
    Store store(8, 100);
    store.add(mark("blood", 0, 1, 20));
    store.add(mark("bullet", 0, 2, 20));
    store.add(mark("blood", .019f, 3, 20));
    store.add(mark("blood", .05f, 4, 20));
    return expect(store.marks().size() == 3 && store.marks()[0].texture == "bullet" &&
            store.marks()[1].start_time == 3 && store.marks()[2].start_time == 4,
        "a mark must replace only one with its texture within 2 cm");
}

bool the_oldest_marks_give_way()
{
    Store store(3, 12);
    for (int index = 0; index != 5; ++index)
        store.add(mark("blood", static_cast<float>(index), static_cast<float>(index), 20));
    const bool by_count = store.marks().size() == 3 && store.marks()[0].start_time == 2;
    store.add(mark("blood", 9, 9, 20, 3));
    const bool by_vertices = store.marks().size() == 2 && store.vertex_count() == 12 &&
        store.marks()[0].start_time == 4;
    store.add(mark("blood", 10, 10, 20, 5));
    return expect(by_count, "the mark count must stay within its limit") &&
        expect(by_vertices, "the vertex count must stay within its limit") &&
        expect(store.marks().size() == 2, "a mark that never fits must not evict others");
}

bool frames_batch_facing_marks_by_texture()
{
    std::vector<R5WallmarkBatch<std::string>> batches;
    const auto append = [&](const Store::Mark& source, float z, float age) {
        r5_append_facing_wallmark(source, age, {0, 0, z},
            r5_wallmark_batch(batches, source.texture));
    };
    append(mark("blood", 0, 0, 20), 5, .5f);
    append(mark("bullet", 0, 0, 20), 5, 0.f);
    append(mark("blood", 1, 0, 20), 5, 1.f);
    append(mark("blood", 2, 0, 20), -5, 0.f);
    return expect(batches.size() == 2 && batches[0].vertices.size() == 6 &&
                batches[1].vertices.size() == 3,
               "marks must share one batch per texture and hide from behind") &&
        expect(batches[0].vertices[0].normal_hemi == 127U << 24U &&
                batches[0].vertices[3].normal_hemi == 255U << 24U &&
                batches[0].vertices[1].uv0 == std::array<float, 2>{1, 0},
            "a vertex must carry the age and texture coordinates of its mark");
}
} // namespace r5_wallmarks_tests

int R5WallmarksTests(int, char**)
{
    using namespace r5_wallmarks_tests;

    return marks_age_and_expire() && a_similar_mark_is_replaced() &&
            the_oldest_marks_give_way() && frames_batch_facing_marks_by_texture() ?
        EXIT_SUCCESS : EXIT_FAILURE;
}
