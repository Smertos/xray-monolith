module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main63;
import std.compat;
export import xr.core;
export import xr.engine15;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base;
export import xr.game.base13;
export import xr.game.base14;
export import xr.game.base17;
export import xr.game.base18;
export import xr.game.base21;
export import xr.game.base3;
export import xr.game.base36;
export import xr.game.main.leaf12;
export import xr.game.main11;
import xr.third.lua;
export extern "C++"
{
#include "xrServerEntities/xrServer_Objects_Alife_Smartcovers.h"
#include "xrGame/level_changer.h"
#include "xrGame/game_sv_deathmatch.h"
#include "xrGame/game_sv_teamdeathmatch.h"
#include "xrGame/game_sv_artefacthunt.h"
#include "xrGame/game_sv_capture_the_artefact.h"
}
