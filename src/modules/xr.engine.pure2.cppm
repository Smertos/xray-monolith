module;
#include "xrPrelude.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>
export module xr.engine.pure2;
import std.compat;
export import xr.engine.pure;
export extern "C++"
{
#include "xrEngine/Platform/SdlPlatformRuntime.h"
#include "xrEngine/Platform/SdlCursorPolicy.h"
#include "xrEngine/Platform/SdlKeyboardTranslation.h"
#include "xrEngine/Platform/SdlMouseTranslation.h"
#include "xrPlatformRuntime/PlatformRuntimeBackend.h"
#include "xrEngine/Platform/SdlVulkanBridge.h"
#include "xrImageCodec/ImageCodec.h"
#include "xrImageCodec/StbImageWriteAdapter.h"
#include "xrInputSystem/LegacyTextEncoding.h"
}
