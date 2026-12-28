// EffectorPP.cpp: implementation of the CEffectorFall class.
//
//////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine10;
#endif

#ifndef XR_MODULES
#include "stdafx.h"
#include "EffectorPP.h"
#include "CameraManager.h"
#endif

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEffectorPP::CEffectorPP(EEffectorPPType type, f32 lifeTime, bool free_on_remove)
	: bOverlap(true)
{
	eType = type;
	fLifeTime = lifeTime;
	bFreeOnRemove = free_on_remove;
}

CEffectorPP::~CEffectorPP()
{
}

BOOL CEffectorPP::Process(SPPInfo& PPInfo)
{
	fLifeTime -= Device.fTimeDelta;
	return TRUE;
}
