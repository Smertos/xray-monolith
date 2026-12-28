#pragma once

#ifndef XR_MODULES
#include "WeaponMagazined.h"
#include "script_export_space.h"
#endif

class CWeaponFN2000 : public CWeaponMagazined
{
private:
	typedef CWeaponMagazined inherited;
public:
	CWeaponFN2000();
	virtual ~CWeaponFN2000();
DECLARE_SCRIPT_REGISTER_FUNCTION
};
