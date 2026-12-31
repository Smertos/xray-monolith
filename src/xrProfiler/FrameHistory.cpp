#include "FrameHistory.h"

#include <cstdio>

namespace xray::profiler
{
const char* phase_name(Phase phase) noexcept
{
    static constexpr std::array<const char*, PhaseCount> names = {
        "loading_step", "platform_events", "update", "game_events", "spawn_events", "objects",
        "destroy_objects", "scheduler", "alife", "physics", "lua", "player_script", "begin_frame", "draw",
        "screen_statistics", "end_frame", "second_thread_work", "frame_limiter", "lights", "visibility", "static_submission", "dynamic_submission", "skinning", "new_materials",
        "model_upload", "details", "hud_submission", "shadow_casters", "render_scene", "scene_upload",
        "ui", "record_graph", "wait_for_gpu", "acquire_image", "submit", "present",
        "wait_for_second_thread", "wait_before_input"};
    static_assert(names.back() != nullptr);
    const auto index = static_cast<std::size_t>(phase);
    return index < names.size() ? names[index] : "unknown";
}

float unexplained_ms(const FrameTimes& frame) noexcept
{
    float rest = frame.total_ms;
    for (std::size_t phase = 0; phase != PhaseCount; ++phase)
    {
        if (outermost(static_cast<Phase>(phase)))
            rest -= frame.phase_ms[phase];
    }
    return rest;
}

FrameHistory::FrameHistory() : frames_(Capacity), long_frames_(LongFrames), cores_("/sys") {}

void FrameHistory::begin_frame(Clock::time_point now) noexcept
{
    const std::uint64_t ticks = __rdtsc();
    if (started_)
    {
        current_.total_ms = std::chrono::duration<float, std::milli>(now - begin_).count();
        current_.gpu_clock = gpu_clock();
        read_processor(now);
        if (current_.total_ms > 0)
            ticks_per_ms_ = static_cast<double>(ticks - begin_ticks_) / current_.total_ms;
        if (current_.total_ms > LongFrame)
            keep_items();
        frames_[count_ % Capacity] = current_;
        ++count_;
    }
    else
    {
        // Another frame can have been long ago.
        main_thread_ = std::this_thread::get_id();
        usage_known_ = read_thread_usage(usage_);
    }
    current_ = {.number = current_.number + 1};
    for (SlowItem& item : items_)
        item.ms = 0;
    begin_ = now;
    begin_ticks_ = ticks;
    started_ = true;
}

void FrameHistory::read_processor(Clock::time_point now) noexcept
{
    ThreadUsage usage;
    if (!usage_known_ || !read_thread_usage(usage))
        return;
    current_.processor_ms = static_cast<float>(usage.processor_ms - usage_.processor_ms);
    const auto count = [](std::uint64_t value, std::uint64_t before) {
        return static_cast<std::uint16_t>(std::min<std::uint64_t>(value - before, UINT16_MAX));
    };
    current_.disk_faults = count(usage.disk_faults, usage_.disk_faults);
    current_.waits = count(usage.waits, usage_.waits);
    current_.preemptions = count(usage.preemptions, usage_.preemptions);
    current_.core = usage.core;
    usage_ = usage;
    if (now - clock_read_ > std::chrono::milliseconds(200))
    {
        clock_read_ = now;
        clock_core_ = usage.core;
        clock_mhz_ = static_cast<std::uint16_t>(cores_.clock_mhz(usage.core));
    }
    if (clock_core_ == usage.core)
        current_.core_mhz = clock_mhz_;
}

const SlowItems* FrameHistory::slow_items(std::uint32_t number) const noexcept
{
    const auto found = std::ranges::find(long_frames_, number, &LongFrameItems::number);
    return found != long_frames_.end() && found->total_ms > 0 ? &found->items : nullptr;
}

// Replaces the shortest one, or one that has left the history.
void FrameHistory::keep_items() noexcept
{
    const auto value = [this](const LongFrameItems& frame) {
        return frame.number + Capacity > current_.number ? frame.total_ms : 0.f;
    };
    const auto shortest = std::ranges::min_element(long_frames_, {}, value);
    if (current_.total_ms > value(*shortest))
        *shortest = {current_.number, current_.total_ms, items_};
}

void FrameHistory::set_slowest_item(SlowItem& item, float milliseconds, const char* name) noexcept
{
    item.ms = milliseconds;
    std::snprintf(item.name.data(), item.name.size(), "%s", name ? name : "");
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
