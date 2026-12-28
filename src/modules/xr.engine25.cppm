module;
#include "xrModules.h"
export module xr.engine25;
import std.compat;
export import xr.engine.pure;
export import xr.engine18;
export import xr.engine2;
export import xr.inputsystem.pure;
import xr.core;
export extern "C++"
{
#include "xrEngine/xr_input.h"
}
