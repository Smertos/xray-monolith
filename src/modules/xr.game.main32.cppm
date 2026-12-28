module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main32;
import std.compat;
export import xr.game.base19;
export import xr.game.main24;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/property_evaluator_const.h"
#include "xrGame/property_evaluator_const_inline.h"
#include "xrGame/property_evaluator_member.h"
#include "xrGame/property_evaluator_member_inline.h"
#include "xrGame/agent_manager_properties.h"
#include "xrGame/script_property_evaluator_wrapper.h"
#include "xrGame/object_actions.h"
#include "xrGame/wrapper_abstract.h"
}
