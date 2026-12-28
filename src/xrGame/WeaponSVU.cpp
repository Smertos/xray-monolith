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
#include "WeaponSVU.h"
#endif

CWeaponSVU::CWeaponSVU(void)
{
}

CWeaponSVU::~CWeaponSVU(void)
{
}

using namespace luabind;

#pragma optimize("s",on)
void CWeaponSVU::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponSVU, CGameObject>("CWeaponSVU")
		.def(constructor<>())
	];
}
