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
#include "WeaponGroza.h"
#endif

CWeaponGroza::CWeaponGroza() : CWeaponMagazinedWGrenade(SOUND_TYPE_WEAPON_SUBMACHINEGUN)
{
}

CWeaponGroza::~CWeaponGroza()
{
}

using namespace luabind;

#pragma optimize("s",on)
void CWeaponGroza::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponGroza, CGameObject>("CWeaponGroza")
		.def(constructor<>())
	];
}
