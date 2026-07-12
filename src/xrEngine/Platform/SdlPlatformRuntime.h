#pragma once

#include <memory>

namespace xray
{
namespace platform
{
class PlatformRuntime;

std::unique_ptr<PlatformRuntime> create_sdl_platform_runtime();

// Temporary Win32 compatibility bridge for engine systems that still require
// an HWND. Keep native handles out of PlatformRuntime's ordinary contract.
void* win32_native_window_handle(PlatformRuntime& runtime);
} // namespace platform
} // namespace xray
