module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main12;
import std.compat;
export import xr.cdb;
export import xr.engine2;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base2;
export import xr.game.base3;
export import xr.game.base41;
export import xr.game.main11;
import xr.core;
export extern "C++"
{
#include "xrGame/Level_Bullet_Manager.h"
#include "xrGame/game_cl_base_weapon_usage_statistic.h"
#include "xrGame/accumulative_states.h"
#include "xrGame/bone_groups.h"
#include "xrGame/ammunition_groups.h"
}
