#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf8;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "Mincer.h"
#include "RadioactiveZone.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CMincer::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CMincer, CGameObject>("CMincer")
		.def(constructor<>()),
		class_<CRadioactiveZone, CGameObject>("CRadioactiveZone")
		.def(constructor<>())
	)];
}
