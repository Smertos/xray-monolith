// windows.h conflicts with the engine's headers, so this file stays on its own.
#ifdef XR_MODULES
#include <stdio.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure3;
#endif
#ifndef XR_MODULES
#include "R5SampledImageStreaming.h"
#endif

#include <cstdio>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace xray::render::r5
{
std::uint64_t r5_available_system_memory() noexcept
{
#if defined(_WIN32)
    MEMORYSTATUSEX status = {};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? status.ullAvailPhys : 0;
#else
    std::FILE* file = std::fopen("/proc/meminfo", "r");
    if (!file)
        return 0;
    char line[128];
    unsigned long long kilobytes = 0;
    while (std::fgets(line, sizeof(line), file) &&
        std::sscanf(line, "MemAvailable: %llu kB", &kilobytes) != 1)
    {
    }
    std::fclose(file);
    return kilobytes * 1024U;
#endif
}
} // namespace xray::render::r5
