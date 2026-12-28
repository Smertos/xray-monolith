#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.ui.leaf3;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "UIMapInfo.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CUIMapInfo::script_register(lua_State* L)
{
	module(L)
	[
		class_<CUIMapInfo, CUIWindow>("CUIMapInfo")
		.def(constructor<>())
		.def("Init", &CUIMapInfo::InitMapInfo)
		.def("InitMap", &CUIMapInfo::InitMap)
	];
}
