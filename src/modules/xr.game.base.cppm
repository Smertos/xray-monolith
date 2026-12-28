module;
#include "xrModules.h"
export module xr.game.base;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/gametype_chooser.h"
}
