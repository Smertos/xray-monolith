#pragma once

#include <chrono>
#include <thread>

namespace xray
{
// Lets a frame begin at the earliest a given time after the one before.
class FrameLimiter final
{
public:
    using Clock = std::chrono::steady_clock;

    void wait(std::chrono::duration<double> frame_time)
    {
        const Clock::time_point next = last_ + std::chrono::duration_cast<Clock::duration>(frame_time);
        // The system wakes a thread too late by up to this time. Sleeping for the rest too
        // would make the frames uneven.
#if defined(_WIN32)
        constexpr std::chrono::milliseconds Late{2};
#else
        constexpr std::chrono::milliseconds Late{1};
#endif
        if (next - Clock::now() > Late)
            std::this_thread::sleep_until(next - Late);
        do
            last_ = Clock::now();
        while (last_ < next);
    }

private:
    Clock::time_point last_ = Clock::now();
};
} // namespace xray
