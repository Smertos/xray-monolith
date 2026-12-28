module;
#include "xrModules.h"
export module xr.game.ik;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrGame/ik/aint.h"
#include "xrGame/ik/math3d.h"
#include "xrGame/ik/Dof7control.h"
#include "xrGame/ik/eqn.h"
#include "xrGame/ik/jtlimits.h"
#include "xrGame/ik/eulersolver.h"
#include "xrGame/ik/limb.h"
#include "xrGame/ik_anim_state.h"
}
