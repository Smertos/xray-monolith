module;
#include "xrModules.h"
export module xr.engine9;
import std.compat;
export import xr.engine2;
import xr.core;
export extern "C++"
{
#include "xrEngine/MbHelpers.h"
#include "xrEngine/GameFont.h"
}
