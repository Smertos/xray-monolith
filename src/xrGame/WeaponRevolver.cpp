#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine20;
import xr.game.base16;
import xr.game.base41;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif
#include "WeaponRevolver.h"
#ifndef XR_MODULES
#include "ParticlesObject.h"
#include "Actor.h"
#endif

CWeaponRevolver::CWeaponRevolver()
{
	m_eSoundClose = ESoundTypes(SOUND_TYPE_WEAPON_RECHARGING);
	SetPending(FALSE);
}

CWeaponRevolver::~CWeaponRevolver(void)
{
}

void CWeaponRevolver::Load(LPCSTR section)
{
	inherited::Load(section);

	m_sounds.LoadSound(section, "snd_close", "sndClose", false, m_eSoundClose);
}

void CWeaponRevolver::PlayAnimReload()
{
	VERIFY(GetState()==eReload);
	if (iAmmoElapsed == 1)
	{
		PlayHUDMotion("anm_reload_1", TRUE, this, GetState());
	}
	else if (iAmmoElapsed == 2)
	{
		PlayHUDMotion("anm_reload_2", TRUE, this, GetState());
	}
	else if (iAmmoElapsed == 3)
	{
		PlayHUDMotion("anm_reload_3", TRUE, this, GetState());
	}
	else if (iAmmoElapsed == 4)
	{
		PlayHUDMotion("anm_reload_4", TRUE, this, GetState());
	}
	else if (iAmmoElapsed == 5)
	{
		PlayHUDMotion("anm_reload_5", TRUE, this, GetState());
	}
	else
	{
		PlayHUDMotion("anm_reload", TRUE, this, GetState());
	}
}
