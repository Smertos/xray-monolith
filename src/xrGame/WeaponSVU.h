#pragma once

#ifndef XR_MODULES
#include "WeaponCustomPistol.h"
#include "script_export_space.h"
#endif

class CWeaponSVU :
	public CWeaponCustomPistol
{
	typedef CWeaponCustomPistol inherited;
public:
	CWeaponSVU(void);
	virtual ~CWeaponSVU(void);

DECLARE_SCRIPT_REGISTER_FUNCTION
};
