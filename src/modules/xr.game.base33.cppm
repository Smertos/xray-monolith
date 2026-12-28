module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/ode.h"
export module xr.game.base33;
import std.compat;
export import xr.engine3;
export import xr.game.base14;
export import xr.game.base20;
export import xr.game.base25;
export import xr.game.base32;
export import xr.physics2;
import xr.core;
export extern "C++"
{
#include "xrGame/PHSkeleton.h"
#include "xrGame/patrol_point_inline.h"
#include "xrGame/PhysicsSkeletonObject.h"
}
