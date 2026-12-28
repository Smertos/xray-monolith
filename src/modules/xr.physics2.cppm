module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics2;
import std.compat;
export import xr.cdb;
export import xr.engine16;
export import xr.engine5;
export import xr.game.base2;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/PHObject.h"
#include "xrPhysics/ExtendedGeom.h"
#include "xrPhysics/PHDefs.h"
#include "xrPhysics/ICollideValidator.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/IPhysicsShellHolder.h"
}
