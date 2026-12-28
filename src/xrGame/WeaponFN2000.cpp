#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf10;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "WeaponFN2000.h"
#endif

CWeaponFN2000::CWeaponFN2000() : CWeaponMagazined(SOUND_TYPE_WEAPON_SNIPERRIFLE)
{
}

CWeaponFN2000::~CWeaponFN2000()
{
}

using namespace luabind;

#pragma optimize("s",on)
void CWeaponFN2000::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponFN2000, CGameObject>("CWeaponFN2000")
		.def(constructor<>())
	];
}
