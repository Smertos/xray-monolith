#pragma once

#include "../../xrProfiler/Profiler.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>
#include <utility>

namespace xray::render::r5
{
// Does a part of a frame while the main thread does another. The main thread never
// waits for a thread that has not begun: it then does the work itself.
class R5FrameTask final
{
public:
    explicit R5FrameTask(const char* thread_name) : thread_([this, thread_name] { run(thread_name); }) {}
    ~R5FrameTask()
    {
        wait();
        set(State::Stop);
        thread_.join();
    }
    R5FrameTask(const R5FrameTask&) = delete;
    R5FrameTask& operator=(const R5FrameTask&) = delete;

    // Only after wait(). The work must not throw.
    void start(std::function<void()> work)
    {
        work_ = std::move(work);
        set(State::Ready);
    }
    // Afterwards the work is done, and the caller sees what it wrote.
    void wait() noexcept
    {
        if (claim())
            return;
        while (state_.load(std::memory_order_acquire) == State::Running)
            state_.wait(State::Running, std::memory_order_acquire);
    }

private:
    enum class State : std::uint32_t { Idle, Ready, Running, Stop };

    void set(State state) noexcept
    {
        state_.store(state, std::memory_order_release);
        state_.notify_all();
    }
    bool claim() noexcept
    {
        State ready = State::Ready;
        if (!state_.compare_exchange_strong(ready, State::Running, std::memory_order_acq_rel))
            return false;
        work_();
        set(State::Idle);
        return true;
    }
    void run(const char* thread_name) noexcept
    {
        profiler::name_thread(thread_name);
        while (true)
        {
            const State state = state_.load(std::memory_order_acquire);
            if (state == State::Stop)
                return;
            if (state != State::Ready || !claim())
                state_.wait(state, std::memory_order_acquire);
        }
    }

    std::function<void()> work_;
    std::atomic<State> state_ = State::Idle;
    std::thread thread_; // The last member, because it uses the others.
};
} // namespace xray::render::r5
