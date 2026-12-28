module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main27;
import std.compat;
export import xr.engine7;
export import xr.game.base13;
export import xr.game.base19;
export import xr.game.base30;
export import xr.game.base37;
export import xr.game.base41;
export import xr.game.common7;
export import xr.game.main24;
export import xr.game.main25;
export import xr.game.main26;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/action_planner_action_script_inline.h"
#include "xrGame/stalker_planner.h"
#include "xrGame/stalker_planner_inline.h"
#include "xrGame/stalker_alife_planner.h"
#include "xrGame/stalker_anomaly_planner.h"
#include "xrGame/stalker_death_planner.h"
#include "xrGame/stalker_danger_planner.h"
#include "xrGame/stalker_combat_planner.h"
#include "xrGame/stalker_danger_unknown_planner.h"
#include "xrGame/stalker_danger_in_direction_planner.h"
#include "xrGame/stalker_danger_grenade_planner.h"
#include "xrGame/stalker_danger_by_sound_planner.h"
#include "xrGame/stalker_kill_wounded_planner.h"
#include "xrGame/stalker_get_distance_planner.h"
#include "xrGame/stalker_low_cover_planner.h"
#include "xrGame/stalker_search_planner.h"
#include "xrGame/script_action_wrapper.h"
#include "xrGame/script_action_wrapper_inline.h"
#include "xrGame/agent_manager_actions.h"
#include "xrGame/agent_manager_planner.h"
#include "xrGame/actor_anim_defs.h"
#include "xrGame/stalker_low_cover_actions.h"
#include "xrGame/stalker_danger_planner_inline.h"
}
