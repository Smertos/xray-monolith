module;
#include "xrModules.h"
export module xr.engine17;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrEngine/IPhysicsGeometry.h"
#include "xrPhysics/PHImpact.h"
#include "xrEngine/cl_intersect.h"
}
