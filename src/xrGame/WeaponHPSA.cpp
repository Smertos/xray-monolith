#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main20;
#endif
#ifndef XR_MODULES
#include "pch_script.h"

#include "WeaponHPSA.h"
#endif

CWeaponHPSA::CWeaponHPSA() : CWeaponPistol()
{
}

CWeaponHPSA::~CWeaponHPSA()
{
}
