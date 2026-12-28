////////////////////////////////////////////////////////////////////////////
//	Module 		: script_effector_wrapper.cpp
//	Created 	: 06.02.2004
//  Modified 	: 06.02.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script effector wrapper class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf22;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_effector_wrapper.h"
#endif

CScriptEffectorWrapper::~CScriptEffectorWrapper()
{
}

bool CScriptEffectorWrapper::process(SPPInfo* pp)
{
	return (::luabind::call_member<bool>(this, "process", pp));
}

bool CScriptEffectorWrapper::process_static(CScriptEffector* tpLuaEffector, SPPInfo* pp)
{
	return (!!tpLuaEffector->CScriptEffector::process(pp));
}
