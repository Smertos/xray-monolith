module;
#include "xrModules.h"
export module xr.game.ai;
import std.compat;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base39;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/ai_monsters_anims.h"
#include "xrGame/stalker_animation_pair.h"
#include "xrGame/stalker_animation_state.h"
#include "xrGame/stalker_animation_data.h"
#include "xrGame/stalker_animation_state_inline.h"
}
