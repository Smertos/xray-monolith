#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.monsters3;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "controller.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CController::script_register(lua_State* L)
{
	module(L)
	[
		class_<CController, CGameObject>("CController")
		.def(constructor<>())
	];
}
