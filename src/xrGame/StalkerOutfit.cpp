#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base41;
import xr.game.main8;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "StalkerOutfit.h"
#include "ActorHelmet.h"
#endif

CStalkerOutfit::CStalkerOutfit()
{
}

CStalkerOutfit::~CStalkerOutfit()
{
}

using namespace luabind;

#pragma optimize("s",on)
void CStalkerOutfit::script_register(lua_State* L)
{
	module(L)
	[
		class_<CStalkerOutfit, CGameObject>("CStalkerOutfit")
		.def(constructor<>())
	];
}
