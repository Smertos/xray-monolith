module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf24;
import std.compat;
export import xr.game.base4;
export import xr.game.base41;
export import xr.game.main24;
export import xr.game.main25;
export import xr.game.main26;
export import xr.game.main30;
export import xr.game.main32;
export import xr.game.main56;
import xr.core;
export extern "C++"
{
#include "xrGame/wrapper_abstract_inline.h"
#include "xrGame/smart_cover_planner_actions.h"
#include "xrGame/smart_cover_planner_actions_inline.h"
#include "xrGame/smart_cover_loophole_planner_actions.h"
#include "xrGame/smart_cover_loophole_planner_actions_inline.h"
#include "xrGame/smart_cover_evaluators.h"
#include "xrGame/stalker_alife_actions.h"
#include "xrGame/stalker_alife_task_actions.h"
#include "xrGame/smart_cover_default_behaviour_planner.hpp"
#include "xrGame/smart_cover_default_behaviour_planner_inline.hpp"
#include "xrGame/stalker_danger_property_evaluators.h"
}
