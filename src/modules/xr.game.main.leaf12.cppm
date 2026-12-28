module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf12;
import std.compat;
export import xr.engine19;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base18;
export import xr.game.base21;
export import xr.game.base30;
export import xr.game.base41;
export import xr.game.main11;
export import xr.game.main28;
import xr.core;
export extern "C++"
{
#include "xrGame/game_sv_mp_team.h"
#include "xrGame/actor_mp_server.h"
#include "xrGame/cdkey_ban_list.h"
#include "xrGame/game_sv_mp.h"
#include "xrGame/actor_mp_client.h"
}
