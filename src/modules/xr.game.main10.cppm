module;
#include "xrModules.h"
#include "macros/lua.h"
export module xr.game.main10;
import std.compat;
export import xr.game.base14;
export import xr.game.base2;
export import xr.game.base5;
export import xr.game.base8;
export import xr.game.base9;
export import xr.third.lua;
import xr.core;
export extern "C++"
{
#include "xrGame/GameTask.h"
#include "xrGame/InfoPortion.h"
#include "xrGame/GametaskManager.h"
}
