#include "R5InputPacer.h"

#include <cstdio>
#include <functional>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace r5_input_pacer_tests
{
using xray::render::r5::R5InputPacer;
using Ms = R5InputPacer::Milliseconds;
using Time = R5InputPacer::Clock::time_point;

void Require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

struct Result
{
    double frame_ms = 0;
    double delay_ms = 0;
};

// The main thread, a GPU and two frames in flight, as in VulkanCore. "blocks" is a present
// that returns when the picture before is on the screen, as with FIFO on Wayland.
Result Play(std::function<double()> cpu, std::function<double()> gpu, bool blocks, bool late,
    double limit_ms = 0)
{
    constexpr std::size_t Frames = 4000, Skipped = 200;
    const auto after = [](Time time, double ms) {
        return time + std::chrono::duration_cast<R5InputPacer::Clock::duration>(Ms(ms));
    };
    R5InputPacer pacer;
    std::vector<Time> submitted(Frames), finished(Frames);
    std::vector<double> gpu_ms(Frames);
    Time now{}, limiter{};
    bool collected = false;
    Result result;
    for (std::size_t frame = 2; frame != Frames; ++frame)
    {
        limiter = std::max(now, after(limiter, limit_ms));
        now = limiter;
        if (late)
        {
            // As in VulkanCore::wait_before_input.
            if (const auto until = pacer.input_time(false))
                now = std::max(now, std::min(*until, finished[frame - 2]));
            collected = finished[frame - 2] <= now;
            if (collected)
            {
                pacer.frame_finished(finished[frame - 2], Ms(gpu_ms[frame - 2]));
                if (const auto until = pacer.input_time(true))
                    now = std::max(now, std::min(*until, finished[frame - 1]));
            }
        }
        const Time input = now;
        const double work = cpu();
        now = std::max(after(now, work), finished[frame - 2]);
        if (!collected)
            pacer.frame_finished(finished[frame - 2], Ms(gpu_ms[frame - 2]));
        pacer.frame_submitted(now, Ms(work));
        submitted[frame] = now;
        gpu_ms[frame] = gpu();
        finished[frame] = after(std::max(now, finished[frame - 1]), gpu_ms[frame]);
        if (blocks)
            now = std::max(now, finished[frame - 1]);
        if (frame >= Skipped)
            result.delay_ms += Ms(finished[frame] - input).count() / (Frames - Skipped);
    }
    result.frame_ms = Ms(finished.back() - finished[Skipped - 1]).count() / (Frames - Skipped);
    return result;
}

void InputIsYoungerAtTheSameFrameRate()
{
    // About this much, and sometimes a much slower frame.
    const auto times = [](double usual, double slow, unsigned seed) {
        return [usual, slow, random = std::mt19937(seed)]() mutable {
            const auto share = [&random] { return static_cast<double>(random()) / std::mt19937::max(); };
            const double extra = share() < .05 ? slow * share() : 0.;
            return usual * (.9 + .2 * share()) + extra;
        };
    };
    struct Case
    {
        const char* name;
        double cpu, gpu;
        bool blocks;
        double limit;
        // At least so much younger.
        double gain;
    };
    for (const Case& test : {
             Case{"GPU limit, present blocks", 20., 36., true, 0., 5.},
             Case{"GPU limit, present returns at once", 20., 36., false, 0., 35.},
             Case{"cellar, present blocks", 8., 18., true, 0., 2.},
             Case{"cellar, present returns at once", 8., 18., false, 0., 15.},
             Case{"processor limit", 20., 12., true, 0., -.5},
             Case{"processor limit, present returns at once", 20., 12., false, 0., -.5},
             Case{"both alike", 19., 19., true, 0., -.5},
             Case{"both alike, present returns at once", 19., 19., false, 0., 0.},
             Case{"frame limiter", 6., 8., true, 25., -.5}})
    {
        const auto play = [&](bool late) {
            return Play(times(test.cpu, 12., 1), times(test.gpu, 8., 2), test.blocks, late, test.limit);
        };
        const Result before = play(false);
        const Result after = play(true);
        std::printf("%-42s frame %.2f -> %.2f ms, delay %.1f -> %.1f ms\n", test.name,
            before.frame_ms, after.frame_ms, before.delay_ms, after.delay_ms);
        Require(after.frame_ms <= before.frame_ms * 1.015, std::string(test.name) + ": fewer frames");
        Require(before.delay_ms - after.delay_ms >= test.gain, std::string(test.name) + ": old input");
    }
}

void WaitsForTheRightFrame()
{
    using std::chrono::milliseconds;
    R5InputPacer pacer;
    for (int frame = 0; frame != 31; ++frame)
    {
        pacer.frame_finished(Time{}, Ms(30.));
        pacer.frame_submitted(Time{}, Ms(5.));
    }
    Require(!pacer.input_time(true), "a prediction from too few frames");
    pacer.frame_finished(Time{milliseconds(90)}, Ms(30.));
    pacer.frame_submitted(Time{milliseconds(100)}, Ms(5.));
    pacer.frame_submitted(Time{milliseconds(110)}, Ms(5.));
    // The GPU needs 30 ms, the game 5, and 2 are spare. The older frame ends at 130.
    Require(pacer.input_time(false) == Time{milliseconds(153)}, "wrong time while two frames wait");
    pacer.frame_finished(Time{milliseconds(140)}, Ms(30.));
    Require(pacer.input_time(true) == Time{milliseconds(163)}, "wrong time after the older frame");
    pacer.frame_submitted(Time{milliseconds(150)}, Ms(5.));
    Require(pacer.input_time(true) == Time{milliseconds(173)}, "wrong time for a GPU that waits");
}
} // namespace r5_input_pacer_tests

int R5InputPacerTests(int, char**)
{
    using namespace r5_input_pacer_tests;
    try
    {
        WaitsForTheRightFrame();
        InputIsYoungerAtTheSameFrameRate();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
