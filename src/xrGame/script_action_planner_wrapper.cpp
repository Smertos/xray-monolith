////////////////////////////////////////////////////////////////////////////
//	Module 		: script_action_planner_wrapper.cpp
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script action planner wrapper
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
#include "script_action_planner_wrapper.h"
#include "script_game_object.h"
#endif
#include "ai_debug.h"

void CScriptActionPlannerWrapper::setup(CScriptGameObject* object)
{
#ifdef LOG_ACTION
	set_use_log								(!!psAI_Flags.test(aiGOAPScript));
#endif
	::luabind::call_member<void>(this, "setup", object);
}

void CScriptActionPlannerWrapper::setup_static(CScriptActionPlanner* planner, CScriptGameObject* object)
{
	planner->CScriptActionPlanner::setup(object);
}

void CScriptActionPlannerWrapper::update()
{
#ifdef LOG_ACTION
	if ((psAI_Flags.test(aiGOAPScript) && !m_use_log) || (!psAI_Flags.test(aiGOAPScript) && m_use_log))
		set_use_log							(!!psAI_Flags.test(aiGOAPScript));
#endif

	::luabind::call_member<void>(this, "update");
}

void CScriptActionPlannerWrapper::update_static(CScriptActionPlanner* planner)
{
	planner->CScriptActionPlanner::update();
}
