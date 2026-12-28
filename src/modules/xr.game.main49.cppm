module;
#include "xrModules.h"
export module xr.game.main49;
import std.compat;
export import xr.engine2;
export import xr.game.base2;
export import xr.game.base9;
import xr.core;
export extern "C++"
{
#include "xrGame/alife_time_manager.h"
#include "xrGame/alife_time_manager_inline.h"
#include "xrGame/autosave_manager.h"
#include "xrGame/autosave_manager_inline.h"
}
