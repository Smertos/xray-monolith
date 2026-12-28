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
#include "WeaponLR300.h"
#endif

CWeaponLR300::CWeaponLR300() : CWeaponMagazined(SOUND_TYPE_WEAPON_SUBMACHINEGUN)
{
}

CWeaponLR300::~CWeaponLR300()
{
}

using namespace luabind;

#pragma optimize("s",on)
void CWeaponLR300::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponLR300, CGameObject>("CWeaponLR300")
		.def(constructor<>())
	];
}
