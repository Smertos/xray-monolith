module;
#include "xrModules.h"
export module xr.game.base15;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/PHNetState.h"
#include "xrServerEntities/PHSynchronize.h"
}
