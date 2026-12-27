#include "../../src/xrEngine/FreezeDetector.h"

#include <cstdio>
#include <cstdlib>

namespace freeze_detector_tests
{
std::atomic<int> freezes = 0;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(EXIT_FAILURE);
}
} // namespace freeze_detector_tests

int FreezeDetectorTests(int, char**)
{
    using namespace freeze_detector_tests;
    using namespace std::chrono_literals;

    const auto start = std::chrono::steady_clock::now();
    {
        CFreezeDetector detector([] { ++freezes; }, {.frame = 300ms, .loading_step = 1h, .check = 5ms, .repeat = 1h});
        for (int frame = 0; frame != 100; ++frame)
        {
            detector.frame(false);
            std::this_thread::sleep_for(5ms);
        }
        require(freezes == 0, "normal frames were a freeze");
        detector.frame(true);
        std::this_thread::sleep_for(500ms);
        require(freezes == 0, "loading was a freeze");
        detector.frame(false);
        for (int wait = 0; wait != 1000 && freezes == 0; ++wait)
            std::this_thread::sleep_for(5ms);
        require(freezes == 1, "a freeze was not found");
    }
    // It was waiting for an hour.
    require(std::chrono::steady_clock::now() - start < 60s, "the thread did not stop at once");
    std::puts("freeze detector: ok");
    return EXIT_SUCCESS;
}
