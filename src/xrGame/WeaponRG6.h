#pragma once

#ifndef XR_MODULES
#include "RocketLauncher.h"
#endif
#include "WeaponShotgun.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CWeaponRG6 : public CRocketLauncher,
                   public CWeaponShotgun
{
	typedef CRocketLauncher inheritedRL;
	typedef CWeaponShotgun inheritedSG;

public:
	virtual ~CWeaponRG6();
	virtual BOOL net_Spawn(CSE_Abstract* DC);
	virtual void Load(LPCSTR section);
	virtual void OnEvent(NET_Packet& P, u16 type);

#ifdef CROCKETLAUNCHER_CHANGE
	virtual void UnloadRocket();
#endif

protected:
	virtual void FireStart();
	virtual u8 AddCartridge(u8 cnt);

DECLARE_SCRIPT_REGISTER_FUNCTION
};
