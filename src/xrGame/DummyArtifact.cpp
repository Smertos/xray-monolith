///////////////////////////////////////////////////////////////
// DummyArtifact.cpp
// DummyArtefact - артефакт пустышка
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
#include "DummyArtifact.h"
#include "../xrPhysics/PhysicsShell.h"
#endif


CDummyArtefact::CDummyArtefact(void)
{
}

CDummyArtefact::~CDummyArtefact(void)
{
}

void CDummyArtefact::Load(LPCSTR section)
{
	inherited::Load(section);
}
