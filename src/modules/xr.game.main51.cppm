module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main51;
import std.compat;
export import xr.core;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base21;
export import xr.game.main11;
export import xr.game.main12;
export extern "C++"
{
#include "xrGame/game_events_handler.h"
#include "xrGame/player_state_param.h"
#include "xrGame/state_arguments_functions.h"
#include "xrGame/obsolete_queue.h"
#include "xrGame/hits_store.h"
#include "xrGame/kills_store.h"
}
