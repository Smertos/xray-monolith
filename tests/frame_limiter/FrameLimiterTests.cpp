// The frame limiter keeps the frame rate and sleeps while it waits.
#include "FrameLimiter.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>

int FrameLimiterTests(int, char**)
{
    using namespace std::chrono_literals;
    using Clock = xray::FrameLimiter::Clock;
    const auto require = [](bool condition, const char* message) {
        if (condition)
            return;
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::fflush(stderr);
        std::_Exit(EXIT_FAILURE);
    };
    constexpr int Frames = 60;
    xray::FrameLimiter limiter;
    limiter.wait(0s);
    const std::clock_t work = std::clock();
    const Clock::time_point begin = Clock::now();
    Clock::time_point last = begin;
    for (int frame = 0; frame != Frames; ++frame)
    {
        limiter.wait(16ms);
        const Clock::time_point now = Clock::now();
        // The limiter counts from its own look at the clock, just before this one.
        require(now - last > 15ms, "a frame begins too early");
        last = now;
    }
    const std::chrono::duration<double, std::milli> time = last - begin;
    const double busy = 1000. * static_cast<double>(std::clock() - work) / CLOCKS_PER_SEC;
    std::printf("frame limiter: %d frames in %.1f ms, busy for %.1f ms\n", Frames, time.count(), busy);
#if !defined(_WIN32) // clock() counts the time of the wall there.
    require(busy < time.count() / 3, "the limiter does not sleep");
#endif

    // A frame that took too long does not wait, and the next ones do not catch up.
    std::this_thread::sleep_for(40ms);
    const Clock::time_point late = Clock::now();
    limiter.wait(16ms);
    require(Clock::now() - late < 15ms, "a late frame waits");
    limiter.wait(16ms);
    require(Clock::now() - late > 15ms, "a frame after a late one is too short");
    return EXIT_SUCCESS;
}
