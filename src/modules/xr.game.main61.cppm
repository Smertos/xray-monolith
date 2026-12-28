module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main61;
import std.compat;
export import xr.cdb;
export import xr.engine2;
export import xr.engine8;
export import xr.game.base21;
export import xr.game.base22;
export import xr.game.base41;
export import xr.game.main15;
export import xr.game.main60;
export import xr.third.fastdelegate;
import xr.core;
export extern "C++"
{
#include "xrGame/game_cl_mp.h"
}
