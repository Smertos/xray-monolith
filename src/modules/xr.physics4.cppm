module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics4;
import std.compat;
export import xr.engine16;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/CycleConstStorage.h"
#include "xrPhysics/PHInterpolation.h"
#include "xrPhysics/BlockAllocator.h"
#include "xrPhysics/physics_scripted.h"
#include "xrPhysics/PHBaseBodyEffector.h"
#include "xrPhysics/PHContactBodyEffector.h"
}
