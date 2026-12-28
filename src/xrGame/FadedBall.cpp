///////////////////////////////////////////////////////////////
// FadedBall.cpp
// FadedBall - артефакт блеклый шар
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
import xr.physics2;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "FadedBall.h"
#include "../xrPhysics/PhysicsShell.h"
#endif


CFadedBall::CFadedBall(void)
{
}

CFadedBall::~CFadedBall(void)
{
}

void CFadedBall::Load(LPCSTR section)
{
	inherited::Load(section);
}
