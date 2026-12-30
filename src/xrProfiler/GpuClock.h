#pragma once

#include "FrameHistory.h"

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace xray::profiler
{
// The files in which the i915 driver of Linux tells the clock of an Intel GPU and what
// holds it back. Other drivers and systems do not have them.
class GpuClockFiles final
{
public:
    // The folder is /sys except in tests. The numbers are those of the primary node of the
    // device, which Vulkan tells. A computer can have several GPUs.
    GpuClockFiles(const std::filesystem::path& sys, std::int64_t major, std::int64_t minor);

    bool available() const noexcept { return maximum_mhz_ != 0; }
    GpuClock read() const;
    // Of the chip.
    unsigned maximum_mhz() const noexcept { return maximum_mhz_; }
    std::vector<std::string> limit_names(const GpuClock& clock) const;

private:
    std::filesystem::path folder_;
    unsigned maximum_mhz_ = 0;
    // The names of GpuClock::limits, from bit 0 on.
    std::vector<std::string> limits_;
};

// Gives the clock to the frame history five times a second, on a thread of its own.
class GpuClockSampler final
{
public:
    explicit GpuClockSampler(GpuClockFiles files);
    ~GpuClockSampler();
    GpuClockSampler(const GpuClockSampler&) = delete;
    GpuClockSampler& operator=(const GpuClockSampler&) = delete;

    const GpuClockFiles& files() const noexcept { return files_; }

private:
    const GpuClockFiles files_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    std::thread thread_;
};
} // namespace xray::profiler
