////////////////////////////////////////////////////////////////////////////
//	Module 		: script_property_evaluator_wrapper.cpp
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script property evaluator wrapper
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.game.base16;
import xr.game.base19;
import xr.game.base21;
import xr.game.base41;
import xr.game.main.leaf14;
import xr.game.main32;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_property_evaluator_wrapper.h"
#include "script_game_object.h"
#include "ai_space.h"
#include "script_engine.h"
#endif

void CScriptPropertyEvaluatorWrapper::setup(CScriptGameObject* object, CPropertyStorage* storage)
{
	::luabind::call_member<void>(this, "setup", object, storage);
}

void CScriptPropertyEvaluatorWrapper::setup_static(CScriptPropertyEvaluator* evaluator, CScriptGameObject* object,
                                                   CPropertyStorage* storage)
{
	evaluator->CScriptPropertyEvaluator::setup(object, storage);
}

bool CScriptPropertyEvaluatorWrapper::evaluate()
{
	try
	{
		return (::luabind::call_member<bool>(this, "evaluate"));
	}
#ifdef DEBUG
	catch(::luabind::cast_failed &exception) {
#ifdef LOG_ACTION
		ai().script_engine().script_log (ScriptStorage::eLuaMessageTypeError,"SCRIPT RUNTIME ERROR : evaluator [%s] returns value with not a %s type!",m_evaluator_name,exception.info()->name());
#else
		ai().script_engine().script_log (ScriptStorage::eLuaMessageTypeError,"SCRIPT RUNTIME ERROR : evaluator returns value with not a %s type!",exception.info()->name());
#endif
	}
#endif
	catch (...)
	{
		//Alundaio: m_evaluator_name
		ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
		                                "SCRIPT RUNTIME ERROR : evaluator [%s] returns value with not a bool type!",
		                                m_evaluator_name);
	}
	return (false);
}

bool CScriptPropertyEvaluatorWrapper::evaluate_static(CScriptPropertyEvaluator* evaluator)
{
	return (evaluator->CScriptPropertyEvaluator::evaluate());
}
