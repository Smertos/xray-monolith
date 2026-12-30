#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <optional>

namespace xray::render::r5
{
// While the GPU is the slower part, a frame that the game has finished lies there until
// the GPU has drawn the one before, and its input gets old. This tells how long the game
// can wait before it reads the input, so that the frame arrives just before the GPU needs
// it.
class R5InputPacer final
{
public:
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;

    // "cpu_time" is the time since the input of the frame, without the waits in between.
    void frame_submitted(Clock::time_point now, Milliseconds cpu_time) noexcept
    {
        submitted_before_ = submitted_;
        submitted_ = now;
        cpu_[cpu_count_++ % cpu_.size()] = cpu_time;
    }
    void frame_finished(Clock::time_point time, Milliseconds gpu_time) noexcept
    {
        finished_ = time;
        gpu_[gpu_count_++ % gpu_.size()] = gpu_time;
    }

    // When to read the input of the next frame. Two frames are submitted, and the GPU may
    // have finished the older one, but not the newest. Nothing without enough frames.
    std::optional<Clock::time_point> input_time(bool older_finished) const noexcept
    {
        if (cpu_count_ < cpu_.size() || gpu_count_ < gpu_.size())
            return std::nullopt;
        // A frame that comes too late lets the GPU idle, and that costs more than some
        // milliseconds of delay. So this expects a slow frame of the game and a fast one
        // of the GPU. Only every tenth frame of the game may take longer.
        std::array<Milliseconds, CpuFrames> cpu = cpu_;
        const auto slow = cpu.begin() + CpuFrames * 9 / 10;
        std::ranges::nth_element(cpu, slow);
        const Milliseconds fast = std::ranges::min(gpu_);
        const auto after = [](Clock::time_point time, Milliseconds duration) {
            return time + std::chrono::duration_cast<Clock::duration>(duration);
        };
        // The GPU begins a frame when it has it and has finished the one before.
        const Clock::time_point older = older_finished ? finished_ :
            after(std::max(submitted_before_, finished_), fast);
        return after(std::max(submitted_, older), fast - *slow - Margin);
    }

private:
    static constexpr std::size_t CpuFrames = 32;
    static constexpr std::size_t GpuFrames = 8;
    static constexpr Milliseconds Margin{2.};

    std::array<Milliseconds, CpuFrames> cpu_ = {};
    std::array<Milliseconds, GpuFrames> gpu_ = {};
    std::size_t cpu_count_ = 0;
    std::size_t gpu_count_ = 0;
    Clock::time_point submitted_before_ = {};
    Clock::time_point submitted_ = {};
    Clock::time_point finished_ = {};
};
} // namespace xray::render::r5
