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
#include "WeaponVintorez.h"
#endif

CWeaponVintorez::CWeaponVintorez(void) : CWeaponMagazined(SOUND_TYPE_WEAPON_SNIPERRIFLE)
{
}

CWeaponVintorez::~CWeaponVintorez(void)
{
}

using namespace luabind;

#pragma optimize("s",on)
void CWeaponVintorez::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponVintorez, CGameObject>("CWeaponVintorez")
		.def(constructor<>())
	];
}
