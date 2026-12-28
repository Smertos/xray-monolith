#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf3;
import xr.game.main.leaf8;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "HairsZone.h"
#include "AmebaZone.h"
#include "NoGravityZone.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CHairsZone::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CHairsZone, CGameObject>("CHairsZone")
		.def(constructor<>()),
		class_<CAmebaZone, CGameObject>("CAmebaZone")
		.def(constructor<>()),
		class_<CNoGravityZone, CGameObject>("CNoGravityZone")
		.def(constructor<>())
	)];
}
