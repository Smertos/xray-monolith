///////////////////////////////////////////////////////////////
// ThornArtifact.cpp
// ThornArtefact - артефакт колючка
///////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf4;
import xr.physics2;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "ThornArtifact.h"
#include "../xrPhysics/PhysicsShell.h"
#endif


CThornArtefact::CThornArtefact(void)
{
}

CThornArtefact::~CThornArtefact(void)
{
}

void CThornArtefact::Load(LPCSTR section)
{
	inherited::Load(section);
}
