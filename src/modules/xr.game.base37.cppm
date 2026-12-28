module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.game.base37;
import std.compat;
export import xr.cdb;
export import xr.engine20;
export import xr.game.base36;
export import xr.game.base4;
import xr.core;
export extern "C++"
{
#include "xrGame/ZoneCampfire.h"
#include "xrGame/movement_manager_space.h"
#include "xrGame/ai_monster_space.h"
}
