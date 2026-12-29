#pragma once

#include "R5FrameCapture.h"

#include <atomic>
#include <chrono>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

class R5RenderInterface;

namespace xray::render::r5
{
class VulkanCore;

// Draws that differ only in their place in the world.
struct R5CapturedDraws
{
    std::string object;  // The section of the object, or what else drew it.
    std::string model;
    std::string shader;
    std::string texture;
    std::string lightmap;
    bool camera = false; // Otherwise only a shadow map needs it.
    bool hud = false;
    std::uint32_t count = 0;
    std::uint64_t triangles = 0;
};

// Writes the folder of a capture, on a thread of its own, because compressing the
// pictures takes seconds. The game continues meanwhile.
class R5CaptureWriter final
{
public:
    ~R5CaptureWriter();

    bool busy() const noexcept { return thread_.joinable(); }
    // Reads the state of the game now, on the main thread.
    void start(const VulkanCore& core, std::vector<CapturedImage> images, std::vector<R5CapturedDraws> draws);
    // Reports the end. Call it once per frame.
    void update();
    // Waits for the end and reports it.
    void finish();
    // What the player reads for some seconds, or nothing.
    std::string_view notice() const noexcept;
    void show_notice(std::string text);

private:
    enum class State { Idle, Writing, Written, Failed };

    std::thread thread_;
    std::atomic<State> state_ = State::Idle;
    std::string name_;
    std::string notice_;
    std::chrono::steady_clock::time_point notice_end_ = {};
};
} // namespace xray::render::r5
