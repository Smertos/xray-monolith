module;
#include "xrModules.h"
export module xr.game.main14;
import std.compat;
export import xr.physics5;
import xr.core;
export extern "C++"
{
#include "xrGame/PHCommander.h"
#include "xrGame/PHReqComparer.h"
#include "xrGame/RegistryFuncs.h"
#include "xrGame/player_name_modifyer.h"
}
