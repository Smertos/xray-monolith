module;
#include "xrModules.h"
export module xr.engine13;
import std.compat;
export import xr.cdb;
export import xr.engine2;
export import xr.engine9;
export import xr.game.base;
import xr.core;
export extern "C++"
{
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_ObjectPool.h"
#include "xrEngine/ShadersExternalData.h"
#include "xrEngine/IGame_Persistent.h"
}
