#pragma once

#ifndef XR_MODULES
#include "WeaponMagazined.h"
#include "script_export_space.h"
#endif

class CWeaponLR300 : public CWeaponMagazined
{
private:
	typedef CWeaponMagazined inherited;
public:
	CWeaponLR300();
	virtual ~CWeaponLR300();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
