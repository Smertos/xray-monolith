#include "Profiler.h"

#if defined(__linux__)
#include <pthread.h>
#include <unistd.h>
#include <cstring>
#endif

namespace xray::profiler
{
void name_thread(const char* name) noexcept
{
#if defined(__linux__)
    // The name of the main thread is that of the process, which scripts look for.
    if (gettid() == getpid())
        return;
    char short_name[16] = {};
    std::strncpy(short_name, name, sizeof(short_name) - 1);
    pthread_setname_np(pthread_self(), short_name);
#else
    (void)name;
#endif
}
} // namespace xray::profiler

#if defined(XRAY_TRACY)
#include "tracy/Tracy.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace xray::profiler
{
namespace
{
using tracy::MemWrite;
using tracy::QueueType;

static_assert(sizeof(SourceLocation) == sizeof(tracy::SourceLocationData));
static_assert(offsetof(SourceLocation, name) == offsetof(tracy::SourceLocationData, name));
static_assert(offsetof(SourceLocation, function) == offsetof(tracy::SourceLocationData, function));
static_assert(offsetof(SourceLocation, file) == offsetof(tracy::SourceLocationData, file));
static_assert(offsetof(SourceLocation, line) == offsetof(tracy::SourceLocationData, line));
static_assert(offsetof(SourceLocation, color) == offsetof(tracy::SourceLocationData, color));

constinit std::atomic<bool> started = false;
// The same moment on both clocks, from the start of the profiler.
constinit std::int64_t first_ticks = 0;
constinit Clock::time_point first_time = {};
// Zones of a thread must not begin before the last one ended, but a converted
// time can be some nanoseconds off.
constinit thread_local std::int64_t latest_ticks = 0;

std::int64_t to_ticks(Clock::time_point time) noexcept
{
    const Clock::time_point now = Clock::now();
    const std::int64_t ticks = tracy::Profiler::GetTime();
    const double ticks_per_unit = static_cast<double>(ticks - first_ticks) /
        static_cast<double>((now - first_time).count());
    return ticks - static_cast<std::int64_t>(static_cast<double>((now - time).count()) * ticks_per_unit);
}

void write_zone_begin(const SourceLocation& source, std::int64_t ticks) noexcept
{
    TracyQueuePrepare(QueueType::ZoneBegin);
    MemWrite(&item->zoneBegin.time, ticks);
    MemWrite(&item->zoneBegin.srcloc, reinterpret_cast<std::uint64_t>(&source));
    TracyQueueCommit(zoneBeginThread);
}

void write_zone_end(std::int64_t ticks) noexcept
{
    TracyQueuePrepare(QueueType::ZoneEnd);
    MemWrite(&item->zoneEnd.time, ticks);
    TracyQueueCommit(zoneEndThread);
    latest_ticks = ticks;
}

// Tracy asks for the text of a location later, so these stay forever.
const SourceLocation& location_of(std::string_view name)
{
    static std::mutex& mutex = *new std::mutex;
    static auto& locations = *new std::map<std::string, SourceLocation, std::less<>>;
    std::lock_guard lock(mutex);
    auto found = locations.find(name);
    if (found == locations.end())
    {
        found = locations.emplace(std::string(name), SourceLocation{}).first;
        found->second = {found->first.c_str(), "", "", 0, 0};
    }
    return found->second;
}

struct GpuContext
{
    std::uint64_t connection = 0;
    std::int32_t id = tracy::InvalidGpuContextId;
    std::uint16_t next_query = 0;
    Clock::time_point calibrated = {};
};
constinit GpuContext gpu_context;

bool gpu_context_ready() noexcept
{
    return active() && gpu_context.id != tracy::InvalidGpuContextId &&
        gpu_context.connection == tracy::GetProfiler().ConnectionId();
}

void create_gpu_context(std::int64_t gpu, std::int64_t cpu_ticks)
{
    const std::int32_t id = tracy::NextGpuContextId();
    gpu_context.id = id;
    if (id == tracy::InvalidGpuContextId)
        return;

    auto* item = tracy::Profiler::QueueSerial();
    MemWrite(&item->hdr.type, QueueType::GpuNewContext);
    MemWrite(&item->gpuNewContext.cpuTime, cpu_ticks);
    MemWrite(&item->gpuNewContext.gpuTime, gpu);
    MemWrite(&item->gpuNewContext.thread, std::uint32_t{0});
    MemWrite(&item->gpuNewContext.period, 1.f);
    MemWrite(&item->gpuNewContext.context, static_cast<std::uint8_t>(id));
    MemWrite(&item->gpuNewContext.flags, tracy::GpuContextCalibration);
    MemWrite(&item->gpuNewContext.type, tracy::GpuContextType::Vulkan);
    tracy::Profiler::QueueSerialFinish();
}
} // namespace

namespace detail
{
std::uint64_t begin_zone(const SourceLocation& source) noexcept
{
    const std::uint64_t connection = tracy::GetProfiler().ConnectionId();
    write_zone_begin(source, tracy::Profiler::GetTime());
    return connection;
}

void end_zone(std::uint64_t connection) noexcept
{
    // Another program does not know the beginning.
    const tracy::Profiler& profiler = tracy::GetProfiler();
    if (profiler.IsConnected() && profiler.ConnectionId() == connection)
        write_zone_end(tracy::Profiler::GetTime());
}
} // namespace detail

void start() noexcept
{
    static constinit std::atomic_flag called;
    if (called.test_and_set())
        return;
    try
    {
        std::thread([]
        {
            tracy::StartupProfiler();
            for (const char* name : {"Video memory", "Texture memory", "Process memory"})
                tracy::Profiler::ConfigurePlot(name, tracy::PlotFormatType::Memory, false, true, 0);
            first_ticks = tracy::Profiler::GetTime();
            first_time = Clock::now();
            started.store(true, std::memory_order_release);
        }).detach();
    }
    catch (...)
    {
        // The game also works without a profiler.
    }
}

void begin_frame() noexcept
{
    if (!started.load(std::memory_order_acquire))
        return;
    detail::connected.store(tracy::GetProfiler().IsConnected(), std::memory_order_relaxed);
    tracy::Profiler::SendFrameMark(nullptr);
}

void add_zone(std::string_view name, Clock::time_point begin, Clock::time_point end) noexcept
{
    if (!active())
        return;
    const std::int64_t begin_ticks = std::max(to_ticks(begin), latest_ticks);
    const std::int64_t end_ticks = std::max(to_ticks(end), begin_ticks);
    write_zone_begin(location_of(name), begin_ticks);
    write_zone_end(end_ticks);
}

void plot(const char* name, std::int64_t value) noexcept
{
    if (active())
        tracy::Profiler::PlotData(name, value);
}

void plot_bytes(const char* name, std::uint64_t value) noexcept
{
    plot(name, static_cast<std::int64_t>(value));
}

void message(Severity severity, std::string_view text) noexcept
{
    if (!active())
        return;
    const bool error = severity == Severity::Error;
    tracy::Profiler::LogString(tracy::MessageSourceType::User,
        error ? tracy::MessageSeverity::Error : tracy::MessageSeverity::Warning,
        error ? 0xff4040 : 0xffd040, 0, std::min<std::size_t>(text.size(), 4096), text.data());
}

void set_gpu_clock(std::int64_t gpu, Clock::time_point cpu) noexcept
{
    if (!active())
        return;
    const std::uint64_t connection = tracy::GetProfiler().ConnectionId();
    if (gpu_context.connection != connection)
    {
        gpu_context.connection = connection;
        gpu_context.calibrated = cpu;
        create_gpu_context(gpu, to_ticks(cpu));
        return;
    }
    // Two clocks drift apart by some microseconds per second.
    if (!gpu_context_ready() || cpu - gpu_context.calibrated < std::chrono::seconds(1))
        return;
    const auto passed = std::chrono::duration_cast<std::chrono::nanoseconds>(cpu - gpu_context.calibrated);
    gpu_context.calibrated = cpu;
    auto* item = tracy::Profiler::QueueSerial();
    MemWrite(&item->hdr.type, QueueType::GpuCalibration);
    MemWrite(&item->gpuCalibration.gpuTime, gpu);
    MemWrite(&item->gpuCalibration.cpuTime, to_ticks(cpu));
    MemWrite(&item->gpuCalibration.cpuDelta, static_cast<std::int64_t>(passed.count()));
    MemWrite(&item->gpuCalibration.context, static_cast<std::uint8_t>(gpu_context.id));
    tracy::Profiler::QueueSerialFinish();
}

void add_gpu_zone(std::string_view name, std::int64_t begin, std::int64_t end) noexcept
{
    if (!gpu_context_ready())
        return;
    const SourceLocation& source = location_of(name);
    const auto context = static_cast<std::uint8_t>(gpu_context.id);
    const std::uint32_t thread = tracy::GetThreadHandle();
    const std::uint16_t begin_query = gpu_context.next_query++;
    const std::uint16_t end_query = gpu_context.next_query++;

    auto* item = tracy::Profiler::QueueSerial();
    MemWrite(&item->hdr.type, QueueType::GpuZoneBeginSerial);
    MemWrite(&item->gpuZoneBegin.cpuTime, tracy::Profiler::GetTime());
    MemWrite(&item->gpuZoneBegin.srcloc, reinterpret_cast<std::uint64_t>(&source));
    MemWrite(&item->gpuZoneBegin.thread, thread);
    MemWrite(&item->gpuZoneBegin.queryId, begin_query);
    MemWrite(&item->gpuZoneBegin.context, context);
    tracy::Profiler::QueueSerialFinish();

    item = tracy::Profiler::QueueSerial();
    MemWrite(&item->hdr.type, QueueType::GpuZoneEndSerial);
    MemWrite(&item->gpuZoneEnd.cpuTime, tracy::Profiler::GetTime());
    MemWrite(&item->gpuZoneEnd.thread, thread);
    MemWrite(&item->gpuZoneEnd.queryId, end_query);
    MemWrite(&item->gpuZoneEnd.context, context);
    tracy::Profiler::QueueSerialFinish();

    for (const auto& [query, time] : {std::pair{begin_query, begin}, std::pair{end_query, end}})
    {
        item = tracy::Profiler::QueueSerial();
        MemWrite(&item->hdr.type, QueueType::GpuTime);
        MemWrite(&item->gpuTime.gpuTime, time);
        MemWrite(&item->gpuTime.queryId, query);
        MemWrite(&item->gpuTime.context, context);
        tracy::Profiler::QueueSerialFinish();
    }
}
} // namespace xray::profiler
#endif
