module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main;
import std.compat;
export import xr.engine.pure;
export import xr.engine18;
export import xr.engine2;
export import xr.engine5;
export import xr.game.base16;
export import xr.game.base34;
export import xr.game.base35;
export import xr.game.base37;
export import xr.game.base5;
export import xr.game.common2;
import xr.core;
export extern "C++"
{
#include "xrGame/fire_disp_controller.h"
#include "xrGame/sight_manager_space.h"
#include "xrGame/script_light_inline.h"
#include "xrGame/script_movement_action.h"
#include "xrGame/script_watch_action.h"
#include "xrGame/ai/monsters/monster_sound_defs.h"
#include "xrGame/particle_params.h"
#include "xrGame/particle_params_inline.h"
#include "xrGame/script_particle_action.h"
#include "xrGame/script_particle_action_inline.h"
#include "xrGame/script_object_action.h"
}
