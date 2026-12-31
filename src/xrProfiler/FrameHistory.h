#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <thread>
#include <vector>

#include "ProcessorCores.h"

#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <x86intrin.h>
#endif

// The times of the last frames. A stutter is over before anybody can press a key,
// so this runs all the time. It belongs to the main thread and never allocates
// after the start.
namespace xray::profiler
{
// What the main thread does in a frame. A phase can contain others, and the time
// of the outer one includes them. See outermost().
enum class Phase : std::uint8_t
{
    LoadingStep,
    PlatformEvents,    // The window and the input.
    Update,            // Contains GameEvents to PlayerScript.
    GameEvents,
    SpawnEvents,
    Objects,           // Contains DestroyObjects.
    DestroyObjects,
    Scheduler,         // Contains Alife and most of Lua.
    Alife,             // Only if the second thread does not do it.
    Physics,
    Lua,
    PlayerScript,      // A part of Lua.
    BeginFrame,        // Contains most of WaitForGpu, and AcquireImage.
    Draw,              // Contains Lights to Ui.
    ScreenStatistics,  // See rs_stats.
    EndFrame,          // Contains RecordGraph, Submit and Present.
    SecondThreadWork,  // Had not begun when the main thread was done, so that one did it.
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
// These follow each other, and together they are nearly the whole frame.
constexpr bool outermost(Phase phase) noexcept
{
    switch (phase)
    {
    case Phase::LoadingStep: case Phase::PlatformEvents: case Phase::Update: case Phase::BeginFrame:
    case Phase::Draw: case Phase::ScreenStatistics: case Phase::EndFrame: case Phase::SecondThreadWork:
    case Phase::FrameLimiter: case Phase::WaitForSecondThread: case Phase::WaitBeforeInput: return true;
    default: return false;
    }
}

// Single things that can take long.
enum class Item : std::uint8_t
{
    Object, // An update of it
    Spawn,
    File,   // Found and opened, and read if it is in an archive
    Sound,
    Count,
};
inline constexpr std::size_t ItemCount = static_cast<std::size_t>(Item::Count);
struct SlowItem
{
    float ms = 0;
    std::array<char, 92> name = {};
};
using SlowItems = std::array<SlowItem, ItemCount>;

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
    // Of the main thread. Negative if the system does not tell it, like the four after it.
    float processor_ms = -1;
    std::uint16_t disk_faults = 0;
    std::uint16_t waits = 0;
    std::uint16_t preemptions = 0;
    std::uint16_t core = 0; // Where the frame ended.
    // Zero if it was not read on this core. It is up to 0.2 seconds old.
    std::uint16_t core_mhz = 0;
    std::uint16_t scheduler_updates = 0;
    std::array<float, PhaseCount> phase_ms = {};
    // The object whose script took longest, if that was more than SlowScript.
    float slowest_script_ms = 0;
    std::array<char, 48> slowest_script = {};
};
inline constexpr float SlowScript = 1; // Milliseconds. Also for a SlowItem.

// What none of the outermost phases contains.
float unexplained_ms(const FrameTimes& frame) noexcept;

class FrameHistory final
{
public:
    using Clock = std::chrono::steady_clock;
    // Ten seconds at 400 frames per second, or a minute at 60. Uses less than 1 MB.
    static constexpr std::size_t Capacity = 4096;
    // The history keeps the slowest items of the longest frames, if they took more than this.
    static constexpr float LongFrame = 40; // Milliseconds.
    static constexpr std::size_t LongFrames = 64;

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
    // For any thread, but only what the main thread waits for counts.
    template <typename Name>
    void add_item(Item item, double milliseconds, Name&& name) noexcept
    {
        SlowItem& slowest = items_[static_cast<std::size_t>(item)];
        if (milliseconds > SlowScript && on_main_thread() && milliseconds > slowest.ms)
            set_slowest_item(slowest, static_cast<float>(milliseconds), name());
    }
    void add_scheduler_updates(std::size_t count) noexcept
    {
        current_.scheduler_updates += static_cast<std::uint16_t>(count);
    }
    // Of the counter of the processor, or zero before the second frame.
    double ticks_per_ms() const noexcept { return ticks_per_ms_; }
    bool on_main_thread() const noexcept { return std::this_thread::get_id() == main_thread_; }
    void set_loading() noexcept { current_.loading = true; }
    // The GPU ends a frame later than the CPU.
    std::uint32_t current_number() const noexcept { return current_.number; }
    void set_gpu_time(std::uint32_t number, double milliseconds, double input_delay = -1) noexcept;
    // These two are for any thread.
    void set_gpu_clock(GpuClock clock) noexcept { gpu_clock_.store(clock, std::memory_order_relaxed); }
    GpuClock gpu_clock() const noexcept { return gpu_clock_.load(std::memory_order_relaxed); }

    // Oldest first, without the current one.
    std::vector<FrameTimes> frames() const;
    // Null if the frame was short or is too old, or if many others were longer.
    const SlowItems* slow_items(std::uint32_t number) const noexcept;
    const std::vector<ProcessorCores::Core>& cores() const noexcept { return cores_.cores(); }

private:
    struct LongFrameItems
    {
        std::uint32_t number = 0;
        float total_ms = 0;
        SlowItems items;
    };

    void set_slowest_script(float milliseconds, const char* name) noexcept;
    static void set_slowest_item(SlowItem& item, float milliseconds, const char* name) noexcept;
    void read_processor(Clock::time_point now) noexcept;
    void keep_items() noexcept;

    std::vector<FrameTimes> frames_;
    std::size_t count_ = 0; // Of all time.
    FrameTimes current_;
    SlowItems items_;
    std::vector<LongFrameItems> long_frames_;
    const ProcessorCores cores_;
    ThreadUsage usage_;
    bool usage_known_ = false;
    Clock::time_point clock_read_ = {};
    std::uint16_t clock_core_ = 0;
    std::uint16_t clock_mhz_ = 0;
    std::atomic<std::thread::id> main_thread_ = {};
    std::atomic<GpuClock> gpu_clock_ = GpuClock{};
    Clock::time_point begin_ = {};
    std::uint64_t begin_ticks_ = 0;
    double ticks_per_ms_ = 0;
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

// Measures items that follow each other. There can be hundreds in a frame, so it reads the
// counter of the processor, which takes a fraction of the time of the clock.
class ItemChain final
{
public:
    template <typename Name>
    void next(Item item, Name&& name) noexcept
    {
        const std::uint64_t now = __rdtsc();
        if (static_cast<double>(now - last_) > limit_)
            history_.add_item(item, static_cast<double>(now - last_) / history_.ticks_per_ms(), name);
        last_ = now;
    }

private:
    FrameHistory& history_ = frame_history();
    const double limit_ = history_.ticks_per_ms() > 0 ? history_.ticks_per_ms() * SlowScript :
        std::numeric_limits<double>::infinity();
    std::uint64_t last_ = __rdtsc();
};

// Measures one item from here to the end of the scope. The name must live as long.
class ItemTimer final
{
public:
    ItemTimer(Item item, const char* name) noexcept
        : item_(item), name_(name), begin_(FrameHistory::Clock::now()) {}
    ~ItemTimer()
    {
        frame_history().add_item(item_, std::chrono::duration<double, std::milli>(
            FrameHistory::Clock::now() - begin_).count(), [this] { return name_; });
    }
    ItemTimer(const ItemTimer&) = delete;
    ItemTimer& operator=(const ItemTimer&) = delete;

private:
    const Item item_;
    const char* const name_;
    const FrameHistory::Clock::time_point begin_;
};
} // namespace xray::profiler
