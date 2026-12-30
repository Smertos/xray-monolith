#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

// The times of the last frames. A stutter is over before anybody can press a key,
// so this runs all the time. It belongs to the main thread and never allocates
// after the start.
namespace xray::profiler
{
// What the main thread does in a frame. A phase can contain others, and the time
// of the outer one includes them.
enum class Phase : std::uint8_t
{
    LoadingStep,
    Update,            // Contains Objects to Lua.
    Objects,
    Scheduler,
    Physics,
    Lua,
    FrameLimiter,
    Lights,            // From here to ShadowCasters: what must be drawn.
    Visibility,
    StaticSubmission,
    DynamicSubmission, // Contains Skinning.
    Skinning,
    NewMaterials,      // Of all that is drawn for the first time.
    ModelUpload,       // Of animated models that are drawn for the first time.
    Details,
    HudSubmission,
    ShadowCasters,
    RenderScene,       // Contains SceneUpload.
    SceneUpload,
    Ui,
    RecordGraph,
    WaitForGpu,
    AcquireImage,
    Submit,
    Present,
    WaitForSecondThread,
    WaitBeforeInput,   // See r5_late_input.
    Count,
};
inline constexpr std::size_t PhaseCount = static_cast<std::size_t>(Phase::Count);
const char* phase_name(Phase phase) noexcept;

// See GpuClock.h.
struct GpuClock
{
    // Zero while the GPU sleeps.
    std::uint16_t mhz = 0;
    // What the driver asked for. The chip can give less.
    std::uint16_t requested_mhz = 0;
    // What held the clock back; one bit each, see GpuClockFiles::limit_names.
    std::uint16_t limits = 0;
    bool known = false;
};

struct FrameTimes
{
    std::uint32_t number = 0;
    float total_ms = 0;
    // From the start of the first render-graph node to the end of the last one.
    // Negative without a measurement.
    float gpu_ms = -1;
    // From reading the input to the end of the GPU, when the picture can go to the screen.
    // Negative without a measurement.
    float input_delay_ms = -1;
    // The newest sample at the end of the frame, up to 0.2 seconds old.
    GpuClock gpu_clock;
    // The loading screen hid it.
    bool loading = false;
    std::array<float, PhaseCount> phase_ms = {};
    // The object whose script took longest, if that was more than SlowScript.
    float slowest_script_ms = 0;
    std::array<char, 48> slowest_script = {};
};
inline constexpr float SlowScript = 1; // Milliseconds.

class FrameHistory final
{
public:
    using Clock = std::chrono::steady_clock;
    // Ten seconds at 400 frames per second, or a minute at 60. Uses less than 1 MB.
    static constexpr std::size_t Capacity = 4096;

    FrameHistory();

    // Ends the frame before.
    void begin_frame(Clock::time_point now = Clock::now()) noexcept;
    // Something that must not count as a frame, for example writing a capture.
    void skip_frame() noexcept { started_ = false; }
    void add(Phase phase, double milliseconds) noexcept
    {
        current_.phase_ms[static_cast<std::size_t>(phase)] += static_cast<float>(milliseconds);
    }
    // Asks for the name only if this is the slowest of the frame.
    template <typename Name>
    void add_script(double milliseconds, Name&& name) noexcept
    {
        add(Phase::Lua, milliseconds);
        if (milliseconds > std::max(SlowScript, current_.slowest_script_ms))
            set_slowest_script(static_cast<float>(milliseconds), name());
    }
    void set_loading() noexcept { current_.loading = true; }
    // The GPU ends a frame later than the CPU.
    std::uint32_t current_number() const noexcept { return current_.number; }
    void set_gpu_time(std::uint32_t number, double milliseconds, double input_delay = -1) noexcept;
    // These two are for any thread.
    void set_gpu_clock(GpuClock clock) noexcept { gpu_clock_.store(clock, std::memory_order_relaxed); }
    GpuClock gpu_clock() const noexcept { return gpu_clock_.load(std::memory_order_relaxed); }

    // Oldest first, without the current one.
    std::vector<FrameTimes> frames() const;

private:
    void set_slowest_script(float milliseconds, const char* name) noexcept;

    std::vector<FrameTimes> frames_;
    std::size_t count_ = 0; // Of all time.
    FrameTimes current_;
    std::atomic<GpuClock> gpu_clock_ = GpuClock{};
    Clock::time_point begin_ = {};
    bool started_ = false;
};

FrameHistory& frame_history();

// Measures from here to the end of the scope. Only for the main thread.
class PhaseTimer final
{
public:
    explicit PhaseTimer(Phase phase) noexcept : phase_(phase), begin_(FrameHistory::Clock::now()) {}
    ~PhaseTimer()
    {
        frame_history().add(phase_, std::chrono::duration<double, std::milli>(
            FrameHistory::Clock::now() - begin_).count());
    }
    PhaseTimer(const PhaseTimer&) = delete;
    PhaseTimer& operator=(const PhaseTimer&) = delete;

private:
    const Phase phase_;
    const FrameHistory::Clock::time_point begin_;
};
} // namespace xray::profiler
