#pragma once

#include "WeaponPistol.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CWeaponPM : public CWeaponPistol
{
private:
	typedef CWeaponPistol inherited;
protected:
public:
	CWeaponPM();
	virtual ~CWeaponPM();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
