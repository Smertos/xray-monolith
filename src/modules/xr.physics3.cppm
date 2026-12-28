module;
#include "xrModules.h"
export module xr.physics3;
import std.compat;
export import xr.engine16;
import xr.core;
export extern "C++"
{
#include "xrPhysics/PHUpdateObject.h"
}
