module;
#include "xrModules.h"
export module xr.physics;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrPhysics/xrPhysics.h"
}
