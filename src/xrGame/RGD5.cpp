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
#include "RGD5.h"
#endif

CRGD5::CRGD5(void)
{
}

CRGD5::~CRGD5(void)
{
}

using namespace luabind;

#pragma optimize("s",on)
void CRGD5::script_register(lua_State* L)
{
	module(L)
	[
		class_<CRGD5, CGameObject>("CRGD5")
		.def(constructor<>())
	];
}
