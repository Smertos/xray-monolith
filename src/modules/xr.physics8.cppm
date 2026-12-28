module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics8;
import std.compat;
export import xr.cdb;
export import xr.cdb4;
export import xr.engine16;
export import xr.engine5;
export import xr.game.base2;
export import xr.physics2;
export import xr.physics6;
export import xr.physics7;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/IElevatorState.h"
#include "xrPhysics/ElevatorState.h"
#include "xrPhysics/IColisiondamageInfo.h"
#include "xrPhysics/CalculateTriangle.h"
#include "xrPhysics/GeometryBits.h"
}
