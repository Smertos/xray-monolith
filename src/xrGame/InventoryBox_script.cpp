#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base28;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "InventoryBox.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CInventoryBox::script_register(lua_State *L)
{
	module(L)
		[
			class_<CInventoryBox, CGameObject>("CInventoryBox")
			.def(constructor<>())
			.def("can_take", &CInventoryBox::can_take)
			.def("set_can_take", &CInventoryBox::set_can_take)
			.def("set_closed", &CInventoryBox::set_closed)
		];
}