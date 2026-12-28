#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.monsters.leaf;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "bloodsucker.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CAI_Bloodsucker::script_register(lua_State* L)
{
	module(L)
	[
		class_<CAI_Bloodsucker, CGameObject>("CAI_Bloodsucker")
		.def(constructor<>())
		.def("force_visibility_state", &CAI_Bloodsucker::force_visibility_state)
	];
}
