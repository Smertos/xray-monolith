////////////////////////////////////////////////////////////////////////////
//	Module 		: script_abstract_action.cpp
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script abstract action
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.common2;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_abstract_action.h"
#endif

CScriptAbstractAction::~CScriptAbstractAction()
{
}

bool CScriptAbstractAction::completed()
{
	return (m_bCompleted);
}
