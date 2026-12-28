module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics13;
import std.compat;
export import xr.engine16;
export import xr.engine17;
export import xr.engine6;
export import xr.game.base15;
export import xr.game.base2;
export import xr.physics10;
export import xr.physics2;
export import xr.physics3;
export import xr.physics4;
export import xr.physics7;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/PHShellSplitter.h"
#include "xrPhysics/PHJointDestroyInfo.h"
#include "xrPhysics/PHElement.h"
#include "xrPhysics/PHShell.h"
#include "xrPhysics/PHJoint.h"
#include "xrPhysics/PHMoveStorage.h"
#include "xrPhysics/PHElementInline.h"
#include "xrPhysics/PhysicsShellAnimatorBoneData.h"
#include "xrPhysics/PhysicsShellAnimator.h"
#include "xrPhysics/PHSplitedShell.h"
}
