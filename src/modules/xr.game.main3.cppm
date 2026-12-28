module;
#include "xrModules.h"
export module xr.game.main3;
import std.compat;
export import xr.engine10;
import xr.core;
export extern "C++"
{
#include "xrGame/ActorEffector.h"
#include "xrGame/CameraEffector.h"
}
