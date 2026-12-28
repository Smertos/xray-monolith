module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
#define TEMPLATE_SPECIALIZATION template < typename _Object>
export module xr.game.monsters.leaf6;
import std.compat;
export import xr.cdb4;
export import xr.engine16;
export import xr.engine5;
export import xr.engine6;
export import xr.game.base20;
export import xr.game.base21;
export import xr.game.base22;
export import xr.game.base24;
export import xr.game.base3;
export import xr.game.base41;
export import xr.game.common8;
export import xr.game.main;
export import xr.game.monsters.leaf;
export import xr.game.monsters.leaf5;
export import xr.game.monsters3;
export import xr.game.monsters6;
export import xr.physics2;
export import xr.physics3;
export import xr.third.ode;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/ai/monsters/tushkano/tushkano_state_manager.h"
#include "xrGame/ai/monsters/states/monster_state_controlled_attack_inline.h"
#include "xrGame/ai/monsters/states/monster_state_controlled_follow.h"
#include "xrGame/ai/monsters/states/monster_state_controlled_follow_inline.h"
#include "xrGame/ai/monsters/states/monster_state_controlled_inline.h"
#include "xrGame/ai/monsters/states/monster_state_help_sound.h"
#include "xrGame/ai/monsters/states/monster_state_help_sound_inline.h"
#include "xrGame/ai/monsters/states/state_test_look_actor.h"
#include "xrGame/ai/monsters/states/state_test_look_actor_inline.h"
#include "xrPhysics/PHCapture.h"
#include "xrGame/script_binder_object_wrapper.h"
}
