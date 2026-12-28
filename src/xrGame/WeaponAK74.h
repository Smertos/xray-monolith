#pragma once

#ifndef XR_MODULES
#include "WeaponMagazinedWGrenade.h"
#include "script_export_space.h"
#endif

class CWeaponAK74 : public CWeaponMagazinedWGrenade
{
private:
	typedef CWeaponMagazinedWGrenade inherited;
public:
	CWeaponAK74(ESoundTypes eSoundType = SOUND_TYPE_WEAPON_SUBMACHINEGUN);
	virtual ~CWeaponAK74();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
