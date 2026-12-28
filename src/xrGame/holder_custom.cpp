#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base30;
import xr.game.base41;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "holder_custom.h"
#include "Actor.h"
#endif

bool CHolderCustom::attach_Actor(CGameObject* actor)
{
	m_owner = actor;
	m_ownerActor = smart_cast<CActor*>(actor);

	return true;
}

void CHolderCustom::detach_Actor()
{
	m_owner = NULL;
	m_ownerActor = NULL;
}

#ifdef HOLDERCUSTOM_NEW
CScriptGameObject *CHolderCustom::Owner_script()
{
	return (m_owner) ? m_owner->lua_game_object() : nullptr;
}
#endif