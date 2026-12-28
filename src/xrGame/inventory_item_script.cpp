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
#include "inventory_item.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CInventoryItem::script_register(lua_State *L)
{
	module(L)
		[
			class_<CInventoryItem>("CInventoryItem")
			//.def(constructor<>())
		];
}