#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.trader;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "ai_trader.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CAI_Trader::script_register(lua_State* L)
{
	module(L)
	[
		class_<CAI_Trader, CGameObject>("CAI_Trader")
		.def(constructor<>())
	];
}
