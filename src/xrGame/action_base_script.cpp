////////////////////////////////////////////////////////////////////////////
//	Module 		: action_base_script.cpp
//	Created 	: 28.01.2004
//  Modified 	: 10.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Base action script export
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
import xr.game.main27;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_action_wrapper.h"
#include "script_game_object.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
template <>
void CActionBase<CScriptGameObject>::script_register(lua_State* L)
{
	// planner:action(id) returns a null action for an unknown id. The scripts can
	// still add conditions and effects to it, which must do nothing.
	using CAction = CScriptActionBase;
	using CCondition = CAction::COperatorCondition;
	using ConditionId = CCondition::_condition_type;
	const auto add_precondition = +[](CAction* action, const CCondition& condition)
	{
		if (action)
			action->add_condition(condition);
	};
	const auto add_action_effect = +[](CAction* action, const CCondition& effect)
	{
		if (action)
			action->add_effect(effect);
	};
	const auto remove_precondition = +[](CAction* action, const ConditionId& condition)
	{
		if (action)
			action->remove_condition(condition);
	};
	const auto remove_action_effect = +[](CAction* action, const ConditionId& effect)
	{
		if (action)
			action->remove_effect(effect);
	};

	module(L)
	[
		class_<CScriptActionBase, CScriptActionWrapper>("action_base")
		.def_readonly("object", &CScriptActionBase::m_object)
		.def_readonly("storage", &CScriptActionBase::m_storage)
		.def(constructor<>())
		.def(constructor<CScriptGameObject*>())
		.def(constructor<CScriptGameObject*, LPCSTR>())
		.def("add_precondition", add_precondition)
		.def("add_effect", add_action_effect)
		.def("remove_precondition", remove_precondition)
		.def("remove_effect", remove_action_effect)
		.def("setup", &CScriptActionBase::setup, &CScriptActionWrapper::setup_static)
		.def("initialize", &CScriptActionBase::initialize, &CScriptActionWrapper::initialize_static)
		.def("execute", &CScriptActionBase::execute, &CScriptActionWrapper::execute_static)
		.def("finalize", &CScriptActionBase::finalize, &CScriptActionWrapper::finalize_static)
		//			.def("weight",						&CScriptActionBase::weight,		&CScriptActionWrapper::weight_static)
		.def("set_weight", &CScriptActionBase::set_weight)
#ifdef LOG_ACTION
			.def("show",						&CScriptActionBase::show)
#endif
	];
}
