////////////////////////////////////////////////////////////////////////////
//	Module 		: script_particle_action.cpp
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script particle action class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine20;
import xr.game.base16;
import xr.game.main;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_particle_action.h"
#include "ParticlesObject.h"
#endif

CScriptParticleAction::~CScriptParticleAction()
{
	//xr_delete			(m_tpParticleSystem);
}

void CScriptParticleAction::SetParticle(LPCSTR caParticleToRun, bool bAutoRemove)
{
	m_caParticleToRun = caParticleToRun;
	m_tGoalType = eGoalTypeParticleAttached;
	m_tpParticleSystem = CParticlesObject::Create(*m_caParticleToRun, BOOL(m_bAutoRemove = bAutoRemove));
	m_bStartedToPlay = false;
	m_bCompleted = false;
}
