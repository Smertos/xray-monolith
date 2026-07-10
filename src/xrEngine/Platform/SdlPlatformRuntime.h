#pragma once

#include <memory>

namespace xray
{
namespace platform
{
class PlatformRuntime;

std::unique_ptr<PlatformRuntime> create_sdl_platform_runtime();

// Temporary R4 bootstrap bridge. Keep native handles out of PlatformRuntime's
// ordinary contract; XRA-74 owns this compatibility edge.
void* r4_native_window_handle(PlatformRuntime& runtime);
} // namespace platform
} // namespace xray
