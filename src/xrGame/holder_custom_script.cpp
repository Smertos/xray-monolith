#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base30;
import xr.game.base41;
import xr.game.main.leaf7;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "holder_custom.h"
#include "HolderEntityObject.h"

#include "script_game_object.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CHolderCustom::script_register(lua_State* L)
{
	module(L)
	[
		class_<CHolderCustom>("holder")
		.def("engaged", &CHolderCustom::Engaged)
		.def("Action", &CHolderCustom::Action)
		//			.def("SetParam",		(void (CHolderCustom::*)(int,Fvector2)) &CHolderCustom::SetParam)
		.def("SetParam", (void (CHolderCustom::*)(int, Fvector))&CHolderCustom::SetParam)
		.def("SetEnterLocked", &CHolderCustom::SetEnterLocked)
		.def("SetExitLocked", &CHolderCustom::SetExitLocked)

#ifdef HOLDERCUSTOM_NEW
		.def("Owner", &CHolderCustom::Owner_script)
#endif
	];
}
