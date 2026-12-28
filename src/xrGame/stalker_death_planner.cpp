////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_death_planner.cpp
//	Created 	: 25.03.2004
//  Modified 	: 27.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker death planner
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
import xr.game.common11;
import xr.game.main.leaf28;
import xr.game.main27;
import xr.game.main30;
import xr.game.main77;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "stalker_death_planner.h"
#include "stalker_death_actions.h"
#include "stalker_decision_space.h"
#include "stalker_property_evaluators.h"
#include "ai/stalker/ai_stalker.h"
#include "script_game_object.h"
#endif

using namespace StalkerDecisionSpace;

CStalkerDeathPlanner::CStalkerDeathPlanner(CAI_Stalker* object, LPCSTR action_name) :
	inherited(object, action_name)
{
}

CStalkerDeathPlanner::~CStalkerDeathPlanner()
{
}

void CStalkerDeathPlanner::setup(CAI_Stalker* object, CPropertyStorage* storage)
{
	inherited::setup(object, storage);

	CScriptActionPlanner::m_storage.set_property(eWorldPropertyDead, false);

	clear();
	add_evaluators();
	add_actions();
}

void CStalkerDeathPlanner::add_evaluators()
{
	add_evaluator(eWorldPropertyPuzzleSolved, xr_new<CStalkerPropertyEvaluatorConst>(false, "resurrecting"));
	add_evaluator(eWorldPropertyDead,
	              xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)0, eWorldPropertyDead, true, true,
	                                                      "completely dead"));
}

void CStalkerDeathPlanner::add_actions()
{
	CStalkerActionBase* action;

	action = xr_new<CStalkerActionDead>(m_object, "dying");
	add_condition(action, eWorldPropertyDead, false);
	add_effect(action, eWorldPropertyDead, true);
	add_operator(eWorldOperatorDying, action);

	action = xr_new<CStalkerActionBase>(m_object, "dead");
	add_condition(action, eWorldPropertyDead, true);
	add_effect(action, eWorldPropertyPuzzleSolved, true);
	add_operator(eWorldOperatorDead, action);
}
