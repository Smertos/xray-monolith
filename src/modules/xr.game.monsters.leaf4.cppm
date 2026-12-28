module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
#define TEMPLATE_SPECIALIZATION template < typename _Object>
export module xr.game.monsters.leaf4;
import std.compat;
export import xr.cdb;
export import xr.engine10;
export import xr.engine2;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base20;
export import xr.game.base21;
export import xr.game.base24;
export import xr.game.base3;
export import xr.game.base31;
export import xr.game.base38;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.common10;
export import xr.game.common7;
export import xr.game.common8;
export import xr.game.main;
export import xr.game.main33;
export import xr.game.main35;
export import xr.game.main36;
export import xr.game.monsters;
export import xr.game.monsters.leaf;
export import xr.game.monsters.leaf3;
export import xr.game.monsters5;
export import xr.game.monsters6;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/pseudodog/pseudodog.h"
#include "xrGame/ai/monsters/pseudodog/psy_dog.h"
#include "xrGame/pp_effector_custom.h"
#include "xrGame/ai/monsters/pseudodog/psy_dog_aura.h"
#include "xrGame/ai/monsters/pseudodog/pseudodog_state_manager.h"
#include "xrGame/ai/monsters/pseudodog/psy_dog_state_manager.h"
#include "xrGame/ai/monsters/poltergeist/poltergeist.h"
#include "xrGame/ai/monsters/poltergeist/poltergeist_state_manager.h"
#include "xrGame/ai/monsters/poltergeist/poltergeist_movement.h"
#include "xrGame/ai/monsters/group_states/group_state_home_point_attack_inline.h"
}
