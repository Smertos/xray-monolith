////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder_object.cpp
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script object binder
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base3;
import xr.game.base41;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_binder_object.h"
#include "script_game_object.h"
#endif

CScriptBinderObject::CScriptBinderObject(CScriptGameObject* object)
{
	m_object = object;
}

CScriptBinderObject::~CScriptBinderObject()
{
#ifdef DEBUG
	if (m_object)
		Msg			("Destroying binded object %s",m_object->Name());
#endif
}

void CScriptBinderObject::reinit()
{
}

void CScriptBinderObject::reload(LPCSTR section)
{
}

bool CScriptBinderObject::net_Spawn(SpawnType DC)
{
	return (true);
}

void CScriptBinderObject::net_Destroy()
{
}

void CScriptBinderObject::net_Import(NET_Packet* net_packet)
{
}

void CScriptBinderObject::net_Export(NET_Packet* net_packet)
{
}

void CScriptBinderObject::shedule_Update(u32 time_delta)
{
}

void CScriptBinderObject::save(NET_Packet* output_packet)
{
}

void CScriptBinderObject::load(IReader* input_packet)
{
}

bool CScriptBinderObject::net_SaveRelevant()
{
	return (false);
}

void CScriptBinderObject::net_Relcase(CScriptGameObject* object)
{
}
