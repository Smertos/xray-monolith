#pragma once

#include "R5FrameCapture.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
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

// One view of a lamp that has a place in the shadow atlas.
struct R5CapturedShadowMap
{
    std::array<float, 3> light = {};
    float range = 0.f;
    std::string view; // "spot", or the side of a point light.
    std::uint32_t size = 0;
    std::string drawn; // Why it was out of date, or nothing.
    bool with_level = false; // Or only what can move.
    std::uint32_t state = 0; // Its place in R5CapturedShadowViews.
    std::string moving; // The first thing in the view that moves.
    float moved = -1.f; // How far that moved, in metres, or below 0.
    std::uint32_t draws = 0;
    std::uint64_t triangles = 0;
};

struct CaptureJob;

// Writes the folder of a capture, on a thread of its own, because compressing the
// pictures takes seconds. The game continues meanwhile.
class R5CaptureWriter final
{
public:
    ~R5CaptureWriter();

    bool busy() const noexcept { return job_ || thread_.joinable(); }
    // Whether it needs the times of the passes of a later frame.
    bool waits_for_times() const noexcept { return job_ != nullptr; }
    // Reads the state of the game now, on the main thread.
    void start(const VulkanCore& core, std::vector<CapturedImage> images,
        std::vector<R5CapturedDraws> draws, const std::vector<R5CapturedShadowMap>& shadow_maps);
    // Reports the end. Call it once per frame, at its end.
    void update(const VulkanCore& core);
    // Writes at once what start has read, with the times that exist.
    void stop_waiting(const VulkanCore& core);
    // Waits for the end and reports it.
    void finish(const VulkanCore* core);
    // What the player reads for some seconds, or nothing.
    std::string_view notice() const noexcept;
    void show_notice(std::string text);

private:
    enum class State { Idle, Writing, Written, Failed };

    void report();

    // Has the picture and the state of the game, but no times yet.
    std::shared_ptr<CaptureJob> job_;
    std::uint32_t frames_to_wait_ = 0;
    std::thread thread_;
    std::atomic<State> state_ = State::Idle;
    std::string name_;
    std::string notice_;
    std::chrono::steady_clock::time_point notice_end_ = {};
};
} // namespace xray::render::r5
