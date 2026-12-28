module;
#include "xrPrelude.h"
export module xr.engine.pure;
import std.compat;
export extern "C++"
{
#include "Include/xrAPI/xrAPI.h"
#include "Include/xrRender/RenderFactory.h"
#include "xrInputContract/InputEvent.h"
#include "xrPlatformRuntime/PlatformRuntime.h"
}
