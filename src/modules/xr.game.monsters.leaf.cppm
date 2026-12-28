module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters.leaf;
import std.compat;
export import xr.engine10;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base2;
export import xr.game.base24;
export import xr.game.base3;
export import xr.game.base5;
export import xr.game.common10;
export import xr.game.common8;
export import xr.game.main;
export import xr.game.main.leaf11;
export import xr.game.monsters2;
export import xr.game.monsters3;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/bloodsucker/bloodsucker.h"
#include "xrGame/ai/monsters/state_defs.h"
#include "xrGame/ai/monsters/state_manager.h"
#include "xrGame/ai/monsters/state.h"
#include "xrGame/ai/monsters/state_inline.h"
#include "xrGame/ai/monsters/monster_state_manager.h"
#include "xrGame/ai/monsters/monster_state_manager_inline.h"
#include "xrGame/ai/monsters/bloodsucker/bloodsucker_state_manager.h"
#include "xrGame/ai/monsters/boar/boar_state_manager.h"
}
