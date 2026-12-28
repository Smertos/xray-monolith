////////////////////////////////////////////////////////////////////////////
//	Module 		: script_rtoken_list_script.cpp
//	Created 	: 21.05.2004
//  Modified 	: 21.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Script rtoken list class export
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.server2;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_rtoken_list.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CScriptRTokenList::script_register(lua_State* L)
{
	module(L)
	[
		class_<CScriptRTokenList>("rtoken_list")
		.def(constructor<>())
		.def("add", &CScriptRTokenList::add)
		.def("remove", &CScriptRTokenList::remove)
		.def("clear", &CScriptRTokenList::clear)
		.def("count", &CScriptRTokenList::size)
		.def("get", &CScriptRTokenList::get)
	];
}
