module;
#include "xrModules.h"
export module xr.game.monsters4;
import std.compat;
export import xr.engine5;
export import xr.engine7;
export import xr.game.common8;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/monster_velocity_space.h"
#include "xrGame/ai/monsters/control_direction_base.h"
#include "xrGame/ai/monsters/control_movement_base.h"
#include "xrGame/ai/monsters/control_animation_base.h"
}
