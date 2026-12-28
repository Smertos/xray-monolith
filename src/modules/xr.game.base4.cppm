module;
#include "xrModules.h"
export module xr.game.base4;
import std.compat;
export import xr.game.base5;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrServerEntities/xrServer_Space.h"
#include "xrServerEntities/script_space_forward.h"
}
