////////////////////////////////////////////////////////////////////////////
//	Module 		: script_zone_script.cpp
//	Created 	: 10.10.2003
//  Modified 	: 11.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Script zone object script export
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf23;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_zone.h"
#include "smart_zone.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CScriptZone::script_register(lua_State* L)
{
	module(L)
	[
		class_<CScriptZone, DLL_Pure>("ce_script_zone")
		.def(constructor<>())
	];
}

void CSmartZone::script_register(lua_State* L)
{
	module(L)
	[
		class_<CSmartZone, DLL_Pure>("ce_smart_zone")
		.def(constructor<>())
	];
}
