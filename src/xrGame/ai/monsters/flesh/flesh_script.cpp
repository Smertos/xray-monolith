#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.monsters.leaf3;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "flesh.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CAI_Flesh::script_register(lua_State* L)
{
	module(L)
	[
		class_<CAI_Flesh, CGameObject>("CAI_Flesh")
		.def(constructor<>())
	];
}
