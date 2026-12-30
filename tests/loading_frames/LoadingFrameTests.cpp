// How many frames of a new level the loading screen hides
#include "LoadingFrames.h"

#include <cstdio>
#include <cstdlib>

namespace loading_frame_tests
{
using namespace xray::loading_frames;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

struct Loading
{
    std::uint32_t frames = 0;
    std::uint32_t turned = 0;
    // Frames in the direction of the player at the end
    std::uint32_t settled = 0;
    bool counted_down = true;
};

// The level is ready after this number of frames.
Loading load(std::uint32_t total, std::uint32_t ready_after)
{
    Loading result;
    for (std::uint32_t left = total; left != 0;)
    {
        ++result.frames;
        turns(left, total) ? ++result.turned : ++result.settled;
        const std::uint32_t next = after_frame(left, total, result.frames >= ready_after);
        // The game acts when five, two and no frames are left.
        if (left <= Last && next != left - 1)
            result.counted_down = false;
        left = next;
        require(result.frames <= total, "the loading screen stays longer than before");
    }
    return result;
}
} // namespace loading_frame_tests

int LoadingFrameTests(int, char**)
{
    using namespace loading_frame_tests;

    const Loading quick = load(60, 0);
    require(quick.frames == 14 && quick.turned == Turn && quick.settled == 6,
        "a level that is ready at once does not end after its first look around");
    require(load(60, 30).frames == 35, "the loading screen does not end when the level is ready");
    require(load(60, 1000).frames == 60, "a level that never gets ready does not end after 60 frames");
    for (std::uint32_t ready = 0; ready != 70; ++ready)
    {
        const Loading loading = load(60, ready);
        require(loading.counted_down, "the last frames were not counted down one by one");
        require(loading.turned == Turn && loading.settled >= Last, "the picture could not settle");
    }
    for (std::uint32_t total = 1; total != 20; ++total)
        require(load(total, 0).frames <= total && load(total, 1000).frames == total, "a short loading changed");

    std::puts("loading frames: ok");
    return EXIT_SUCCESS;
}
