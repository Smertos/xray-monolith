module;
#include "xrModules.h"
export module xr.game.monsters5;
import std.compat;
export import xr.engine7;
export import xr.game.base37;
export import xr.game.common8;
export import xr.game.monsters4;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/controller/controller_animation.h"
#include "xrGame/ai/monsters/control_path_builder_base.h"
#include "xrGame/ai/monsters/control_path_builder_base_inline.h"
#include "xrGame/ai/monsters/monster_cover_manager.h"
#include "xrGame/ai/weighted_random.h"
}
