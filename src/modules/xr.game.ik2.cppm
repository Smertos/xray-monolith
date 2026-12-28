module;
#include "xrModules.h"
export module xr.game.ik2;
import std.compat;
export import xr.engine2;
export import xr.engine6;
export import xr.engine7;
export import xr.game.ik;
export import xr.game.main.leaf6;
export import xr.physics4;
import xr.core;
export extern "C++"
{
#include "xrGame/ik/IKLimb.h"
#include "xrGame/pose_extrapolation.h"
#include "xrGame/ik_object_shift.h"
#include "xrGame/IKLimbsController.h"
#include "xrGame/interactive_motion.h"
#include "xrGame/imotion_position.h"
#include "xrGame/imotion_velocity.h"
#include "xrGame/character_hit_animations_params.h"
}
