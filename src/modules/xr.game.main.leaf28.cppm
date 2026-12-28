module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf28;
import std.compat;
export import xr.game.base13;
export import xr.game.base2;
export import xr.game.base28;
export import xr.game.base32;
export import xr.game.base41;
export import xr.game.common11;
export import xr.game.common2;
export import xr.game.main26;
export import xr.game.main5;
export import xr.game.main58;
export import xr.game.main76;
import xr.core;
export extern "C++"
{
#include "xrGame/stalker_danger_by_sound_actions.h"
#include "xrGame/stalker_danger_grenade_actions.h"
#include "xrGame/stalker_danger_in_direction_actions.h"
#include "xrGame/stalker_danger_unknown_actions.h"
#include "xrGame/stalker_anomaly_actions.h"
#include "xrGame/stalker_death_actions.h"
#include "xrGame/stalker_get_distance_actions.h"
#include "xrGame/stalker_animation_manager_impl.h"
#include "xrGame/stalker_kill_wounded_actions.h"
}
