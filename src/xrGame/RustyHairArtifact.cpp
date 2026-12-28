///////////////////////////////////////////////////////////////
// RustyHairArtifact.cpp
// RustyHairArtefact - артефакт ржавые волосы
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
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "RustyHairArtifact.h"
#endif


CRustyHairArtefact::CRustyHairArtefact(void)
{
}

CRustyHairArtefact::~CRustyHairArtefact(void)
{
}

void CRustyHairArtefact::Load(LPCSTR section)
{
	inherited::Load(section);
}
