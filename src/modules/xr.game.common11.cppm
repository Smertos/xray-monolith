module;
#include "xrModules.h"
export module xr.game.common11;
import std.compat;
export import xr.engine2;
export import xr.game.base32;
export import xr.game.base41;
export import xr.game.common7;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/stalker/ai_stalker_inline.h"
}
