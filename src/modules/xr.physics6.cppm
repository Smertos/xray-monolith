module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics6;
import std.compat;
export import xr.engine16;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/ode_redefine.h"
#include "xrPhysics/MathUtilsOde.h"
#include "xrPhysics/dcylinder/dCylinder.h"
}
