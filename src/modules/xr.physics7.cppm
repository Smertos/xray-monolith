module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics7;
import std.compat;
export import xr.engine16;
export import xr.engine17;
export import xr.physics11;
export import xr.physics2;
export import xr.physics6;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/Geometry.h"
#include "xrPhysics/PHDisabling.h"
#include "xrPhysics/PHGeometryOwner.h"
#include "xrPhysics/PHFracture.h"
}
