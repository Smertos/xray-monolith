#pragma once

#include "WeaponPistol.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CWeaponHPSA : public CWeaponPistol
{
private:
	typedef CWeaponPistol inherited;
protected:
public:
	CWeaponHPSA();
	virtual ~CWeaponHPSA();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
