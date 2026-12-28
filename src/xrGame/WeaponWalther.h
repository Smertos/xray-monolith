#pragma once

//#include "weaponrevolver.h"
#include "WeaponPistol.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CWeaponWalther :
	public CWeaponPistol
{
	typedef CWeaponPistol inherited;
public:
	CWeaponWalther(void);
	virtual ~CWeaponWalther(void);

DECLARE_SCRIPT_REGISTER_FUNCTION
};
