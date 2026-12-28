module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.trader;
import std.compat;
export import xr.cdb;
export import xr.engine2;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base15;
export import xr.game.base17;
export import xr.game.base2;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base27;
export import xr.game.base3;
export import xr.game.base32;
export import xr.game.base35;
export import xr.game.base37;
export import xr.game.base38;
export import xr.game.base39;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.base6;
export import xr.game.main38;
import xr.core;
export extern "C++"
{
#include "xrGame/restricted_object_obstacle.h"
#include "xrGame/magic_box3.h"
#include "xrGame/magic_box3_inline.h"
#include "xrGame/ai/trader/trader_animation.h"
#include "xrGame/ai/trader/ai_trader.h"
}
