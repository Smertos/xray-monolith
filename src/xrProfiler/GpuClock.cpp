#include "GpuClock.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <system_error>
#include <utility>

namespace xray::profiler
{
namespace
{
// Zero if there is no such file.
unsigned read_number(const std::filesystem::path& file)
{
    std::ifstream input(file);
    unsigned value = 0;
    return input >> value ? value : 0;
}

std::string limit_file(const std::string& limit)
{
    return "throttle_reason_" + limit;
}
}

GpuClockFiles::GpuClockFiles(
    const std::filesystem::path& sys, std::int64_t major, std::int64_t minor)
    : folder_(sys / "dev" / "char" / (std::to_string(major) + ':' + std::to_string(minor)) / "gt" / "gt0")
{
    std::error_code error;
    if (!std::filesystem::exists(folder_ / "rps_act_freq_mhz", error))
        return;
    maximum_mhz_ = read_number(folder_ / "rps_RP0_freq_mhz");
    // Somebody has set a lower maximum, for example a program that saves power.
    limits_.push_back("maximum_lowered");
    const std::string prefix = limit_file({});
    for (std::filesystem::directory_iterator file(folder_, error), end; !error && file != end;
         file.increment(error))
    {
        const std::string name = file->path().filename().string();
        // The status is whether there is any reason.
        if (name.starts_with(prefix) && name != limit_file("status"))
            limits_.push_back(name.substr(prefix.size()));
    }
    std::sort(limits_.begin() + 1, limits_.end());
    limits_.resize(std::min<std::size_t>(limits_.size(), 16));
}

GpuClock GpuClockFiles::read() const
{
    GpuClock clock;
    clock.known = available();
    if (!clock.known)
        return clock;
    clock.mhz = static_cast<std::uint16_t>(read_number(folder_ / "rps_act_freq_mhz"));
    clock.requested_mhz = static_cast<std::uint16_t>(read_number(folder_ / "rps_cur_freq_mhz"));
    const unsigned allowed = read_number(folder_ / "rps_max_freq_mhz");
    if (allowed != 0 && allowed < maximum_mhz_)
        clock.limits = 1;
    if (read_number(folder_ / limit_file("status")) == 0)
        return clock;
    for (std::size_t limit = 1; limit != limits_.size(); ++limit)
    {
        if (read_number(folder_ / limit_file(limits_[limit])) != 0)
            clock.limits |= static_cast<std::uint16_t>(1U << limit);
    }
    return clock;
}

std::vector<std::string> GpuClockFiles::limit_names(const GpuClock& clock) const
{
    std::vector<std::string> names;
    for (std::size_t limit = 0; limit != limits_.size(); ++limit)
    {
        if ((clock.limits >> limit & 1) != 0)
            names.push_back(limits_[limit]);
    }
    return names;
}

GpuClockSampler::GpuClockSampler(GpuClockFiles files) : files_(std::move(files))
{
    thread_ = std::thread([this]
    {
        std::unique_lock lock(mutex_);
        while (!stop_)
        {
            lock.unlock();
            frame_history().set_gpu_clock(files_.read());
            lock.lock();
            wake_.wait_for(lock, std::chrono::milliseconds(200), [this] { return stop_; });
        }
    });
}

GpuClockSampler::~GpuClockSampler()
{
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    thread_.join();
    frame_history().set_gpu_clock({});
}
} // namespace xray::profiler
