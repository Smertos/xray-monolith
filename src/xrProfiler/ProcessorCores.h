#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace xray::profiler
{
// What Linux tells about the cores of the processor. Some processors have fast and slow
// ones. Other systems have no such files, so the list is empty there.
class ProcessorCores final
{
public:
    struct Core
    {
        unsigned maximum_mhz = 0; // Zero if unknown.
        bool fast = true;
        std::string clock_file;
    };

    // The folder is /sys except in tests.
    explicit ProcessorCores(const std::filesystem::path& sys);

    const std::vector<Core>& cores() const noexcept { return cores_; }
    // Zero if unknown. Takes some microseconds and does not allocate.
    unsigned clock_mhz(std::size_t core) const noexcept;

private:
    std::vector<Core> cores_;
};

// What the system has counted for this thread since its start.
struct ThreadUsage
{
    double processor_ms = 0;
    std::uint64_t disk_faults = 0; // Memory that had to be read from the disk, also from swap.
    std::uint64_t waits = 0;       // The thread gave the processor away.
    std::uint64_t preemptions = 0; // The system took it away.
    std::uint16_t core = 0;
};
// False if the system does not tell it.
bool read_thread_usage(ThreadUsage& usage) noexcept;
} // namespace xray::profiler
