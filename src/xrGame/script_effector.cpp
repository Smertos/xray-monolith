////////////////////////////////////////////////////////////////////////////
//	Module 		: script_effector.cpp
//	Created 	: 06.02.2004
//  Modified 	: 06.02.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script effector class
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
import xr.game.main.leaf22;
import xr.game.main3;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_effector.h"
#include "Actor.h"
#include "ActorEffector.h"
#endif

CScriptEffector::~CScriptEffector()
{
	Msg("CScriptEffector::~CScriptEffector() called");
}

BOOL CScriptEffector::Process(SPPInfo& pp)
{
	return (!!process(&pp));
}

bool CScriptEffector::process(SPPInfo* pp)
{
	return (!!inherited::Process(*pp));
}

void CScriptEffector::Add()
{
	Actor()->Cameras().AddPPEffector(this);
}

void CScriptEffector::Remove()
{
	Actor()->Cameras().RemovePPEffector(m_tEffectorType);
}
