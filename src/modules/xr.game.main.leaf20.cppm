module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main.leaf20;
import std.compat;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base19;
export import xr.game.base3;
export import xr.game.base37;
export import xr.game.base41;
export import xr.game.common2;
export import xr.game.main.leaf18;
export import xr.game.main24;
export import xr.game.main25;
export import xr.game.main32;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/object_handler_planner.h"
#include "xrGame/object_handler_planner_inline.h"
#include "xrGame/object_property_evaluators.h"
#include "xrGame/object_property_evaluators_inline.h"
#include "xrGame/object_actions_inline.h"
#include "xrGame/object_handler_planner_impl.h"
#include "xrGame/purchase_list.h"
#include "xrGame/purchase_list_inline.h"
#include "xrGame/script_action_planner_action_wrapper.h"
#include "xrGame/script_action_planner_action_wrapper_inline.h"
#include "xrGame/script_action_planner_wrapper.h"
#include "xrGame/script_action_planner_wrapper_inline.h"
}
