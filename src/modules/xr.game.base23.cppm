module;
#include "xrModules.h"
export module xr.game.base23;
import std.compat;
export import xr.game.base2;
import xr.core;
export extern "C++"
{
#include "xrGame/hit_immunity_space.h"
#include "xrGame/hit_immunity.h"
}
