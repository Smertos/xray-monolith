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
#include "WeaponSSRS.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CWeaponSSRS::script_register(lua_State* L)
{
	module(L)
	[
		class_<CWeaponSSRS, CGameObject>("CWeaponSSRS")
		.def(constructor<>())
	];
}
