module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters2;
import std.compat;
export import xr.cdb;
export import xr.engine10;
export import xr.engine5;
export import xr.game.common8;
export import xr.game.main3;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/bloodsucker/bloodsucker_alien.h"
#include "xrGame/ai/monsters/scanning_ability.h"
#include "xrGame/ai/monsters/ai_monster_effector.h"
#include "xrGame/ai/monsters/bloodsucker/bloodsucker_vampire_effector.h"
#include "xrGame/ai/monsters/pseudogigant/pseudo_gigant_step_effector.h"
#include "xrGame/ai/monsters/anti_aim_ability.h"
}
