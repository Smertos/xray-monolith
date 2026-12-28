#pragma once

#ifndef XR_MODULES
#include "../../xrPlatformRuntime/PlatformRuntime.h"
#endif

namespace xray
{
namespace platform
{
// Main-window mouse operations used by legacy engine/UI consumers while SDL
// remains the sole owner of cursor state and coordinates.
ENGINE_API bool main_window_cursor_position(WindowPosition& position);
ENGINE_API bool warp_main_window_cursor(WindowPosition position);

namespace detail
{
void bind_engine_platform_runtime(PlatformRuntime* runtime);
}
} // namespace platform
} // namespace xray
