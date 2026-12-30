#include "FrameHistory.h"

#include <cstdio>

namespace xray::profiler
{
const char* phase_name(Phase phase) noexcept
{
    static constexpr std::array<const char*, PhaseCount> names = {
        "loading_step", "update", "objects", "scheduler", "physics", "lua", "frame_limiter", "lights",
        "visibility", "static_submission", "dynamic_submission", "skinning", "new_materials",
        "model_upload", "details", "hud_submission", "shadow_casters", "render_scene", "scene_upload",
        "ui", "record_graph", "wait_for_gpu", "acquire_image", "submit", "present",
        "wait_for_second_thread", "wait_before_input"};
    static_assert(names.back() != nullptr);
    const auto index = static_cast<std::size_t>(phase);
    return index < names.size() ? names[index] : "unknown";
}

FrameHistory::FrameHistory() : frames_(Capacity) {}

void FrameHistory::begin_frame(Clock::time_point now) noexcept
{
    if (started_)
    {
        current_.total_ms = std::chrono::duration<float, std::milli>(now - begin_).count();
        current_.gpu_clock = gpu_clock();
        frames_[count_ % Capacity] = current_;
        ++count_;
    }
    current_ = {.number = current_.number + 1};
    begin_ = now;
    started_ = true;
}

void FrameHistory::set_slowest_script(float milliseconds, const char* name) noexcept
{
    current_.slowest_script_ms = milliseconds;
    std::snprintf(current_.slowest_script.data(), current_.slowest_script.size(), "%s", name ? name : "");
}

void FrameHistory::set_gpu_time(
    std::uint32_t number, double milliseconds, double input_delay) noexcept
{
    const auto set = [&](FrameTimes& frame) {
        if (frame.number != number)
            return false;
        frame.gpu_ms = static_cast<float>(milliseconds);
        frame.input_delay_ms = static_cast<float>(input_delay);
        return true;
    };
    if (set(current_))
        return;
    for (std::size_t age = 1; age <= 16 && age <= count_; ++age)
    {
        if (set(frames_[(count_ - age) % Capacity]))
            return;
    }
}

std::vector<FrameTimes> FrameHistory::frames() const
{
    std::vector<FrameTimes> result;
    const std::size_t size = count_ < Capacity ? count_ : Capacity;
    result.reserve(size);
    for (std::size_t index = count_ - size; index != count_; ++index)
        result.push_back(frames_[index % Capacity]);
    return result;
}

FrameHistory& frame_history()
{
    static FrameHistory history;
    return history;
}
} // namespace xray::profiler
