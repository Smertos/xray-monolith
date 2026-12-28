////////////////////////////////////////////////////////////////////////////
//	Module 		: action_planner_action_script.cpp
//	Created 	: 28.01.2004
//  Modified 	: 10.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Action planner action script export
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base41;
import xr.game.main.leaf20;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_action_planner_action_wrapper.h"
#include "script_game_object.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
template <>
void CActionPlannerAction<CScriptGameObject>::script_register(lua_State* L)
{
	module(L)
	[
		class_<CScriptActionPlannerAction, bases<CScriptActionPlanner, CScriptActionBase>, CScriptActionPlannerActionWrapper>("planner_action")
		.def(constructor<>())
		.def(constructor<CScriptGameObject*>())
		.def(constructor<CScriptGameObject*, LPCSTR>())
		.def("setup", &CScriptActionPlannerAction::setup, &CScriptActionPlannerActionWrapper::setup_static)
		.def("initialize", &CScriptActionPlannerAction::initialize,
		     &CScriptActionPlannerActionWrapper::initialize_static)
		.def("execute", &CScriptActionPlannerAction::execute, &CScriptActionPlannerActionWrapper::execute_static)
		.def("finalize", &CScriptActionPlannerAction::finalize, &CScriptActionPlannerActionWrapper::finalize_static)
#ifdef LOG_ACTION
			.def("show",						&CScriptActionPlannerAction::show)
#endif
		.def("weight", &CScriptActionPlannerAction::weight, &CScriptActionPlannerActionWrapper::weight_static)
	];
}
