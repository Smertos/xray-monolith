#pragma once

#ifndef XR_MODULES
#include "WeaponMagazinedWGrenade.h"
#include "script_export_space.h"
#endif

class CWeaponGroza :
	public CWeaponMagazinedWGrenade
{
	typedef CWeaponMagazinedWGrenade inherited;
public:
	CWeaponGroza();
	virtual ~CWeaponGroza();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
