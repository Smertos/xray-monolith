module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main58;
import std.compat;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base19;
export import xr.game.base21;
export import xr.game.base3;
export import xr.game.base31;
export import xr.game.base35;
export import xr.game.base37;
export import xr.game.base38;
export import xr.game.base4;
export import xr.game.base41;
export import xr.game.common11;
export import xr.game.common9;
export import xr.game.main24;
export import xr.game.main30;
export import xr.game.main35;
export import xr.game.main42;
export import xr.game.main57;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/stalker_movement_params_inline.h"
#include "xrGame/stalker_movement_manager_base.h"
#include "xrGame/stalker_movement_manager_base_inline.h"
#include "xrGame/static_obstacles_avoider_inline.h"
#include "xrGame/dynamic_obstacles_avoider.h"
#include "xrGame/stalker_movement_manager_obstacles.h"
#include "xrGame/stalker_movement_manager_obstacles_inline.h"
#include "xrGame/stalker_movement_manager_smart_cover.h"
#include "xrGame/stalker_movement_manager_smart_cover_inline.h"
#include "xrGame/dynamic_obstacles_avoider_inline.h"
}
