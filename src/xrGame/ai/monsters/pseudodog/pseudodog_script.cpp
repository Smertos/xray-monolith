#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.monsters.leaf4;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "pseudodog.h"
#include "psy_dog.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CAI_PseudoDog::script_register(lua_State* L)
{
	module(L)
	[
		class_<CAI_PseudoDog, CGameObject>("CAI_PseudoDog")
		.def(constructor<>())
	];
}

void CPsyDog::script_register(lua_State* L)
{
	module(L)
	[
		class_<CPsyDog, CGameObject>("CPsyDog")
		.def(constructor<>())
	];
}

void CPsyDogPhantom::script_register(lua_State* L)
{
	module(L)
	[
		class_<CPsyDogPhantom, CGameObject>("CPsyDogPhantom")
		.def(constructor<>())
	];
}
