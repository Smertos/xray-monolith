#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string_view>

// The connection of the engine to the Tracy profiler, see docs/profiling.md.
// Code of the engine uses the PROF_ macros of xrCore/profiler.h.
//
// Until a program connects, a zone costs one read of a flag.
namespace xray::profiler
{
using Clock = std::chrono::steady_clock;

// The name that debuggers and Tracy show for the calling thread. Linux keeps 15
// characters of it.
void name_thread(const char* name) noexcept;

// The layout is that of Tracy, which reads it at any later time.
struct SourceLocation
{
    const char* name;
    const char* function;
    const char* file;
    std::uint32_t line;
    std::uint32_t color;
};

#if defined(XRAY_TRACY)
namespace detail
{
inline constinit std::atomic<bool> connected = false;
std::uint64_t begin_zone(const SourceLocation& source) noexcept;
void end_zone(std::uint64_t connection) noexcept;
} // namespace detail

// Whether a program records the game. Changes only between two frames.
inline bool active() noexcept
{
    return detail::connected.load(std::memory_order_relaxed);
}

// Returns at once. The profiler accepts connections about 0.2 seconds later.
void start() noexcept;
// The main thread calls this at the start of each frame.
void begin_frame() noexcept;

// Something that has just ended, or whose name is known only at run time. It
// must not contain another zone.
void add_zone(std::string_view name, Clock::time_point begin, Clock::time_point end) noexcept;

// The name must be a literal.
void plot(const char* name, std::int64_t value) noexcept;
void plot_bytes(const char* name, std::uint64_t value) noexcept;

enum class Severity { Warning, Error };
void message(Severity severity, std::string_view text) noexcept;

// Zones of the GPU have nanoseconds of any clock. These functions belong to the
// thread that renders. The first one says which time that clock had at a moment
// of the CPU, and comes before the zones of each frame.
void set_gpu_clock(std::int64_t gpu, Clock::time_point cpu) noexcept;
void add_gpu_zone(std::string_view name, std::int64_t begin, std::int64_t end) noexcept;
#else
namespace detail
{
inline std::uint64_t begin_zone(const SourceLocation&) noexcept { return 0; }
inline void end_zone(std::uint64_t) noexcept {}
} // namespace detail

constexpr bool active() noexcept { return false; }
inline void start() noexcept {}
inline void begin_frame() noexcept {}
inline void add_zone(std::string_view, Clock::time_point, Clock::time_point) noexcept {}
inline void plot(const char*, std::int64_t) noexcept {}
inline void plot_bytes(const char*, std::uint64_t) noexcept {}
enum class Severity { Warning, Error };
inline void message(Severity, std::string_view) noexcept {}
inline void set_gpu_clock(std::int64_t, Clock::time_point) noexcept {}
inline void add_gpu_zone(std::string_view, std::int64_t, std::int64_t) noexcept {}
#endif

// Measures from here to the end of the scope, or to the next part.
class Zone final
{
public:
    explicit Zone(const SourceLocation& source) noexcept
    {
        if (active())
            connection_ = detail::begin_zone(source);
    }

    ~Zone()
    {
        end();
    }

    Zone(const Zone&) = delete;
    Zone& operator=(const Zone&) = delete;

    void end() noexcept
    {
        if (connection_ != 0)
            detail::end_zone(connection_);
        connection_ = 0;
    }

    void next(const SourceLocation& source) noexcept
    {
        end();
        if (active())
            connection_ = detail::begin_zone(source);
    }

private:
    std::uint64_t connection_ = 0;
};

// The function names the zone, unless it has a name of its own.
constexpr const char* zone_name(const char* function, const char* name = nullptr) noexcept
{
    return name ? name : function;
}
} // namespace xray::profiler

#define XRAY_PROFILER_JOIN_(a, b) a##b
#define XRAY_PROFILER_JOIN(a, b) XRAY_PROFILER_JOIN_(a, b)
// Measures from here to the end of the scope. The name must be a literal.
// Without one, the function names the zone.
#define XRAY_PROFILER_ZONE(...) \
    static constexpr xray::profiler::SourceLocation XRAY_PROFILER_JOIN(prof_source_, __LINE__) = { \
        xray::profiler::zone_name(__func__ __VA_OPT__(, ) __VA_ARGS__), __func__, __FILE__, __LINE__, 0}; \
    const xray::profiler::Zone XRAY_PROFILER_JOIN(prof_zone_, __LINE__)( \
        XRAY_PROFILER_JOIN(prof_source_, __LINE__))
