////////////////////////////////////////////////////////////////////////////
//	Module 		: script_monster_action.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script monster action class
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
import xr.game.common2;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_monster_action.h"
#include "script_game_object.h"
#endif

CScriptMonsterAction::~CScriptMonsterAction()
{
}

void CScriptMonsterAction::SetObject(CScriptGameObject* tObj)
{
	m_tObject = tObj->operator CObject*();
}
