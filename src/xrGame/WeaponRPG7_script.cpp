#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main13;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "WeaponRPG7.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CWeaponRPG7::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponRPG7, CGameObject>("CWeaponRPG7")
		.def(constructor<>())
	];
}
