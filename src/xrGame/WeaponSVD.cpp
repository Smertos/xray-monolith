#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf10;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "WeaponSVD.h"
#endif

CWeaponSVD::CWeaponSVD(void)
{
}

CWeaponSVD::~CWeaponSVD(void)
{
}

void CWeaponSVD::switch2_Fire()
{
	m_bFireSingleShot = true;
	bWorking = false;
	SetPending(TRUE);
	m_iShotNum = 0;
	m_bStopedAfterQueueFired = false;
}

void CWeaponSVD::OnAnimationEnd(u32 state)
{
	switch (state)
	{
	case eFire:
		{
			SetPending(FALSE);
		}
		break; // End of reload animation
	}
	inherited::OnAnimationEnd(state);
}

using namespace luabind;

#pragma optimize("s",on)
void CWeaponSVD::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponSVD, CGameObject>("CWeaponSVD")
		.def(constructor<>())
	];
}
