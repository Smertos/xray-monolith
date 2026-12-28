module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main24;
import std.compat;
export import xr.engine2;
export import xr.game.base19;
export import xr.game.base2;
export import xr.game.base22;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/property_storage.h"
#include "xrGame/property_storage_inline.h"
#include "xrGame/action_base.h"
#include "xrGame/action_base_inline.h"
#include "xrGame/property_evaluator.h"
#include "xrGame/property_evaluator_inline.h"
}
