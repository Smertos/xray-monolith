///////////////////////////////////////////////////////////////
// GalantineArtifact.cpp
// GalantineArtefact - артефакт ведбмин студень
///////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf7;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "GalantineArtifact.h"
#endif


CGalantineArtefact::CGalantineArtefact(void)
{
}

CGalantineArtefact::~CGalantineArtefact(void)
{
}

void CGalantineArtefact::Load(LPCSTR section)
{
	inherited::Load(section);
}
