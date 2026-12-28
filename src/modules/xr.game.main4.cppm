module;
#include "xrModules.h"
export module xr.game.main4;
import std.compat;
export import xr.engine7;
import xr.core;
export extern "C++"
{
#include "xrGame/character_hit_animations.h"
#include "xrGame/death_anims.h"
#include "xrGame/animation_utils.h"
}
