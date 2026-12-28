module;
#include "xrModules.h"
export module xr.physics11;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine.pure;
export import xr.physics;
export extern "C++"
{
#include "xrPhysics/stdafx.h"
}
