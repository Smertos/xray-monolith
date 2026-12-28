module;
#include "xrModules.h"
export module xr.game.common2;
import std.compat;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base19;
export import xr.game.base2;
export import xr.game.base28;
export import xr.game.base3;
export import xr.game.base32;
export import xr.game.base37;
export import xr.game.base39;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/object_handler.h"
#include "xrGame/object_handler_inline.h"
#include "xrGame/script_abstract_action.h"
#include "xrGame/script_abstract_action_inline.h"
#include "xrGame/script_animation_action.h"
#include "xrGame/script_animation_action_inline.h"
#include "xrGame/script_action_condition.h"
#include "xrGame/script_action_condition_inline.h"
#include "xrGame/script_monster_action.h"
}
