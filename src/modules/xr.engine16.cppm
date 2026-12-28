module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.engine16;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine.pure;
export import xr.engine2;
export import xr.third.ode;
export extern "C++"
{
#include "xrPhysics/MathUtils.h"
#include "xrPhysics/DisablingParams.h"
#include "xrPhysics/PhysicsExternalCommon.h"
#include "xrPhysics/PhysicsCommon.h"
#include "xrEngine/IPhysicsShell.h"
#include "xrPhysics/iphysics_scripted.h"
#include "xrPhysics/PHItemList.h"
#include "xrPhysics/PHIsland.h"
#include "xrEngine/GameMtlLib.h"
}
