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
#include "WeaponUSP45.h"
#endif

CWeaponUSP45::CWeaponUSP45()
{
}

CWeaponUSP45::~CWeaponUSP45()
{
}

using namespace luabind;

#pragma optimize("s",on)
void CWeaponUSP45::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponUSP45, CGameObject>("CWeaponUSP45")
		.def(constructor<>())
	];
}
