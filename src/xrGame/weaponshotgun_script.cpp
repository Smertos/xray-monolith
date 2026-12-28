#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main21;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "WeaponShotgun.h"
#include "WeaponAutomaticShotgun.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CWeaponShotgun::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CWeaponShotgun, CGameObject>("CWeaponShotgun")
		.def(constructor<>()),
		class_<CWeaponAutomaticShotgun, CGameObject>("CWeaponAutomaticShotgun")
		.def(constructor<>())
	)];
}
