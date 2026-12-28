#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base36;
import xr.game.base37;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "MosquitoBald.h"
#include "ZoneCampfire.h"
#include "TorridZone.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CMosquitoBald::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CTorridZone, CGameObject>("CTorridZone")
			.def(constructor<>()),
		class_<CMosquitoBald, CGameObject>("CMosquitoBald")
			.def(constructor<>())
	)];
}

void CZoneCampfire::script_register(lua_State* L)
{
	module(L)
		[
			class_<CZoneCampfire, CGameObject>("CZoneCampfire")
				.def(constructor<>())
				.def("turn_on", &CZoneCampfire::turn_on_script)
				.def("turn_off", &CZoneCampfire::turn_off_script)
				.def("is_on", &CZoneCampfire::is_on)
		];
}
