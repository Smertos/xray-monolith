#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base36;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "CustomZone.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CCustomZone::script_register(lua_State *L)
{
	module(L)
		[
			class_<CCustomZone, CGameObject>("CCustomZone")
			.def(constructor<>())

		];
}