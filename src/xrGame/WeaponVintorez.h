#pragma once

#ifndef XR_MODULES
#include "WeaponMagazined.h"
#include "script_export_space.h"
#endif

class CWeaponVintorez :
	public CWeaponMagazined
{
	typedef CWeaponMagazined inherited;
public:
	CWeaponVintorez(void);
	virtual ~CWeaponVintorez(void);

DECLARE_SCRIPT_REGISTER_FUNCTION
};
