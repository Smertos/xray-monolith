module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main2;
import std.compat;
export import xr.cdb;
export import xr.game.base2;
export import xr.game.base24;
export import xr.game.base3;
export import xr.game.base30;
export import xr.game.base5;
export import xr.game.main.leaf;
import xr.core;
export extern "C++"
{
#include "xrGame/ActorCondition.h"
#include "xrGame/animation_script_callback.h"
}
