#include "ProcessorCores.h"

#include <algorithm>
#include <charconv>
#include <fstream>

#if defined(__linux__)
#include <fcntl.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace xray::profiler
{
ProcessorCores::ProcessorCores([[maybe_unused]] const std::filesystem::path& sys)
{
#if defined(__linux__)
    const auto read = [](const std::filesystem::path& file) {
        std::ifstream input(file);
        unsigned value = 0;
        return input >> value ? value : 0;
    };
    std::vector<unsigned> speeds;
    const std::filesystem::path folder = sys / "devices" / "system" / "cpu";
    std::error_code error;
    for (std::size_t index = 0; index != 1024; ++index)
    {
        const std::filesystem::path core = folder / ("cpu" + std::to_string(index));
        if (!std::filesystem::exists(core, error))
            break;
        const unsigned maximum = read(core / "cpufreq" / "cpuinfo_max_freq") / 1000;
        const unsigned capacity = read(core / "cpu_capacity");
        speeds.push_back(capacity != 0 ? capacity : maximum);
        cores_.push_back({.maximum_mhz = maximum, .clock_file = (core / "cpufreq" / "scaling_cur_freq").string()});
    }
    // The fast cores of one processor can differ a little.
    const unsigned highest = speeds.empty() ? 0 : *std::ranges::max_element(speeds);
    for (std::size_t index = 0; index != cores_.size(); ++index)
        cores_[index].fast = speeds[index] * 20 >= highest * 17;
#endif
}

unsigned ProcessorCores::clock_mhz([[maybe_unused]] std::size_t core) const noexcept
{
    unsigned khz = 0;
#if defined(__linux__)
    if (core >= cores_.size())
        return 0;
    const int file = open(cores_[core].clock_file.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return 0;
    char text[32];
    const ssize_t size = ::read(file, text, sizeof(text));
    close(file);
    if (size > 0)
        std::from_chars(text, text + size, khz);
#endif
    return khz / 1000;
}

bool read_thread_usage([[maybe_unused]] ThreadUsage& usage) noexcept
{
#if defined(__linux__)
    rusage thread;
    if (getrusage(RUSAGE_THREAD, &thread) != 0)
        return false;
    const auto milliseconds = [](const timeval& time) { return time.tv_sec * 1000. + time.tv_usec / 1000.; };
    usage.processor_ms = milliseconds(thread.ru_utime) + milliseconds(thread.ru_stime);
    usage.disk_faults = static_cast<std::uint64_t>(thread.ru_majflt);
    usage.waits = static_cast<std::uint64_t>(thread.ru_nvcsw);
    usage.preemptions = static_cast<std::uint64_t>(thread.ru_nivcsw);
    const int core = sched_getcpu();
    usage.core = static_cast<std::uint16_t>(core < 0 ? 0 : core);
    return true;
#else
    return false;
#endif
}
} // namespace xray::profiler
