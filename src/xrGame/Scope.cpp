#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf7;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "Scope.h"
#include "Silencer.h"
#include "GrenadeLauncher.h"
#endif

CScope::CScope()
{
}

CScope::~CScope()
{
}

using namespace luabind;

#pragma optimize("s",on)
void CScope::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CScope, CGameObject>("CScope")
		.def(constructor<>()),

		class_<CSilencer, CGameObject>("CSilencer")
		.def(constructor<>()),

		class_<CGrenadeLauncher, CGameObject>("CGrenadeLauncher")
		.def(constructor<>())
	)];
}


