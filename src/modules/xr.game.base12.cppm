module;
#include "xrModules.h"
export module xr.game.base12;
import std.compat;
export import xr.engine24;
export import xr.game.base18;
import xr.core;
export extern "C++"
{
#include "xrNetServer/NET_Client.h"
#include "xrGame/NET_Queue.h"
}
