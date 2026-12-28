#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base24;
import xr.game.main20;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"

#include "Entity.h"
#include "WeaponCustomAuto.h"
#endif

CWeaponAutoPistol::CWeaponAutoPistol() : CWeaponMagazined(SOUND_TYPE_WEAPON_PISTOL)
{
}

CWeaponAutoPistol::~CWeaponAutoPistol()
{
}

void CWeaponAutoPistol::switch2_Fire()
{
	m_bFireSingleShot = true;
	//bWorking					= false;
	m_iShotNum = 0;
	m_bStopedAfterQueueFired = false;
}

void CWeaponAutoPistol::FireEnd()
{
	//if(fShotTimeCounter<=0)
	//{
	//SetPending			(FALSE);
	inherited::FireEnd();
	//}
}

void CWeaponAutoPistol::PlayAnimReload()
{
	inherited::PlayAnimReload();
}
