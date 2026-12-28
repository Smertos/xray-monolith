#pragma once

#include "WeaponPistol.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CWeaponUSP45 :
	public CWeaponPistol
{
	typedef CWeaponPistol inherited;
public:
	CWeaponUSP45();
	virtual ~CWeaponUSP45();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
