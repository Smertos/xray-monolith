///////////////////////////////////////////////////////////////
// ZudaArtifact.cpp
// ZudaArtefact - артефакт "зуда"
///////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main8;
import xr.physics2;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "ZudaArtifact.h"
#include "../xrPhysics/PhysicsShell.h"
#endif


CZudaArtefact::CZudaArtefact(void)
{
}

CZudaArtefact::~CZudaArtefact(void)
{
}

void CZudaArtefact::Load(LPCSTR section)
{
	inherited::Load(section);
}
