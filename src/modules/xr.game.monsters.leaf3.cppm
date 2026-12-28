module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters.leaf3;
import std.compat;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base24;
export import xr.game.base29;
export import xr.game.base37;
export import xr.game.base5;
export import xr.game.common10;
export import xr.game.common8;
export import xr.game.main.leaf11;
export import xr.game.monsters.leaf;
export import xr.game.monsters3;
export import xr.game.monsters4;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/script_sound_type.h"
#include "xrGame/ai/monsters/dog/dog.h"
#include "xrGame/ai/monsters/flesh/flesh.h"
#include "xrGame/ai/monsters/fracture/fracture.h"
#include "xrGame/ai/monsters/controller/controller_state_manager.h"
#include "xrGame/ai/monsters/controller/controller_direction.h"
#include "xrGame/ai/monsters/controller/controller_psy_hit.h"
#include "xrGame/ai/monsters/flesh/flesh_state_manager.h"
#include "xrGame/ai/monsters/group_states/group_state_home_point_attack.h"
#include "xrGame/ai/monsters/fracture/fracture_state_manager.h"
#include "xrGame/ai/monsters/dog/dog_state_manager.h"
}
