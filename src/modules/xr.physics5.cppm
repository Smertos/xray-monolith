module;
#include "xrModules.h"
export module xr.physics5;
import std.compat;
export import xr.cdb;
export import xr.engine16;
import xr.core;
export extern "C++"
{
#include "xrPhysics/IPHWorld.h"
}
