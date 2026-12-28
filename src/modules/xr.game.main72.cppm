module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main72;
import std.compat;
export import xr.cdb;
export import xr.engine2;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base14;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.main11;
export import xr.game.main12;
import xr.core;
export extern "C++"
{
#include "xrGame/saved_game_wrapper.h"
#include "xrGame/saved_game_wrapper_inline.h"
#include "xrGame/script_wallmarks_manager.h"
#include "xrGame/reward_event_generator.h"
#include "xrGame/reward_manager.h"
}
