#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base24;
import xr.game.base41;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"

#include "Entity.h"
#include "WeaponCustomPistol.h"
#endif

CWeaponCustomPistol::CWeaponCustomPistol() : CWeaponMagazined(SOUND_TYPE_WEAPON_PISTOL)
{
}

CWeaponCustomPistol::~CWeaponCustomPistol()
{
}

void CWeaponCustomPistol::switch2_Fire()
{
	m_bFireSingleShot = true;
	bWorking = false;
	m_iShotNum = 0;
	m_bStopedAfterQueueFired = false;
}


void CWeaponCustomPistol::FireEnd()
{
	if (fShotTimeCounter <= 0)
	{
		SetPending(FALSE);
		inherited::FireEnd();
	}
}
