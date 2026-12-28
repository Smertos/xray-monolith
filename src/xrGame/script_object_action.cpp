////////////////////////////////////////////////////////////////////////////
//	Module 		: script_object_action.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script object action class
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
import xr.game.main;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_object_action.h"
#include "script_game_object.h"
#endif

CScriptObjectAction::~CScriptObjectAction()
{
}

void CScriptObjectAction::SetObject(CScriptGameObject* tpLuaGameObject)
{
	m_tpObject = tpLuaGameObject->operator CObject*();
	m_bCompleted = false;
}
