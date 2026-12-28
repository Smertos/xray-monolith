module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters.leaf7;
import std.compat;
export import xr.cdb;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base24;
export import xr.game.base3;
export import xr.game.base5;
export import xr.game.common10;
export import xr.game.common8;
export import xr.game.main.leaf11;
export import xr.game.monsters.leaf;
export import xr.game.monsters3;
export import xr.r5;
import xr.core;
export extern "C++"
{
#include "xrGame/aimers_base.h"
#include "xrGame/poses_blending.h"
#include "xrGame/animation_movement_controller.h"
#include "xrGame/aimers_base_inline.h"
#include "xrGame/aimers_weapon.h"
#include "xrGame/aimers_weapon_inline.h"
#include "xrGame/ai/monsters/zombie/zombie.h"
#include "xrGame/ai/monsters/zombie/zombie_state_manager.h"
#include "xrGame/ai/phantom/phantom.h"
}
