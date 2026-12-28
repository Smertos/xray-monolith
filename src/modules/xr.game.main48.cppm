module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main48;
import std.compat;
export import xr.engine24;
export import xr.engine3;
export import xr.game.base13;
export import xr.game.base14;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base7;
export import xr.game.main.leaf15;
import xr.core;
export extern "C++"
{
#include "xrGame/alife_story_registry.h"
#include "xrGame/alife_story_registry_inline.h"
#include "xrGame/alife_spawn_registry.h"
#include "xrGame/alife_spawn_registry_inline.h"
#include "xrGame/game_sv_mp_vote_flags.h"
}
