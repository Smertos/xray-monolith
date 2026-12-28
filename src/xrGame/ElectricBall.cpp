///////////////////////////////////////////////////////////////
// ElectricBall.cpp
// ElectricBall - артефакт электрический шар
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
#include "ElectricBall.h"
#include "../xrPhysics/PhysicsShell.h"
#endif


CElectricBall::CElectricBall(void)
{
}

CElectricBall::~CElectricBall(void)
{
}

void CElectricBall::Load(LPCSTR section)
{
	inherited::Load(section);
}

void CElectricBall::UpdateCLChild()
{
	inherited::UpdateCLChild();

	if (H_Parent()) XFORM().set(H_Parent()->XFORM());
};
