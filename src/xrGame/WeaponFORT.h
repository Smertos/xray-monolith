#pragma once

#include "WeaponPistol.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CWeaponFORT : public CWeaponPistol
{
private:
	typedef CWeaponPistol inherited;
protected:
public:
	CWeaponFORT();
	virtual ~CWeaponFORT();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
