module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics10;
import std.compat;
export import xr.core;
export import xr.engine16;
export import xr.engine2;
export import xr.engine5;
export import xr.physics2;
export import xr.physics3;
export import xr.physics4;
export import xr.physics5;
export import xr.physics6;
export import xr.third.ode;
export extern "C++"
{
#include "xrPhysics/PHDynamicData.h"
#include "xrPhysics/PHWorld.h"
#include "xrPhysics/Physics.h"
#include "xrPhysics/PHCollideValidator.h"
}
