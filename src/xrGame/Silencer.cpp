///////////////////////////////////////////////////////////////
// Silencer.cpp
// Silencer - апгрейд оружия глушитель 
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

#include "Silencer.h"
#endif
//#include "PhysicsShell.h"

CSilencer::CSilencer()
{
}

CSilencer::~CSilencer()
{
}

BOOL CSilencer::net_Spawn(CSE_Abstract* DC)
{
	return (inherited::net_Spawn(DC));
}

void CSilencer::Load(LPCSTR section)
{
	inherited::Load(section);
}

void CSilencer::net_Destroy()
{
	inherited::net_Destroy();
}

void CSilencer::UpdateCL()
{
	inherited::UpdateCL();
}

void CSilencer::OnH_A_Chield()
{
	inherited::OnH_A_Chield();
}

void CSilencer::OnH_B_Independent(bool just_before_destroy)
{
	inherited::OnH_B_Independent(just_before_destroy);
}

void CSilencer::renderable_Render()
{
	inherited::renderable_Render();
}
