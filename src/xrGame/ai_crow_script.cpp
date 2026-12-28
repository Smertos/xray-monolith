////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_crow_script.cpp
//	Created 	: 24.12.2007
//  Modified 	: 24.12.2007
//	Author		: Alexander Dudin
//	Description : Crow script export
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf14;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "ai/crow/ai_crow.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CAI_Crow::script_register(lua_State* L)
{
	module(L)
	[
		class_<CAI_Crow, CGameObject>("CAI_Crow")
		.def(constructor<>())
	];
}
