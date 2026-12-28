module;
#include "xrModules.h"
export module xr.game.main42;
import std.compat;
export import xr.engine2;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base3;
export import xr.game.base8;
import xr.core;
export extern "C++"
{
#include "xrGame/obstacles_query.h"
#include "xrGame/obstacles_query_inline.h"
#include "xrGame/refreshable_obstacles_query.h"
#include "xrGame/refreshable_obstacles_query_inline.h"
#include "xrGame/static_obstacles_avoider.h"
}
