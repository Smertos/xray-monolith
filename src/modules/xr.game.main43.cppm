module;
#include "xrModules.h"
export module xr.game.main43;
import std.compat;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/quadtree.h"
#include "xrGame/quadtree_inline.h"
#include "xrGame/cover_manager.h"
}
