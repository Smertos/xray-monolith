module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main26;
import std.compat;
export import xr.game.base13;
export import xr.game.base19;
export import xr.game.base2;
export import xr.game.base37;
export import xr.game.base41;
export import xr.game.main24;
import xr.core;
export extern "C++"
{
#include "xrGame/script_game_object_bridge.h"
#include "xrGame/action_script_base.h"
#include "xrGame/action_script_base_inline.h"
#include "xrGame/stalker_base_action.h"
#include "xrGame/stalker_combat_action_base.h"
#include "xrGame/stalker_combat_actions.h"
}
