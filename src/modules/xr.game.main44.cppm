module;
#include "xrModules.h"
#include "macros/lua.h"
export module xr.game.main44;
import std.compat;
export import xr.engine5;
export import xr.game.base21;
export import xr.game.base3;
export import xr.game.main42;
export import xr.game.main43;
export import xr.game.trader;
import xr.core;
export extern "C++"
{
#include "xrGame/moving_objects.h"
#include "xrGame/moving_objects_inline.h"
#include "xrGame/ai_obstacle.h"
#include "xrGame/ai_obstacle_inline.h"
#include "xrGame/callback_info.h"
}
