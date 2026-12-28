#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main72;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "script_wallmarks_manager.h"
#endif

using namespace luabind;

ScriptWallmarksManager* GetManager()
{
	return &g_pGamePersistent->GetWallmarksManager();
}

#pragma optimize("s",on)
template <>
void CScriptWallmarksManager::script_register(lua_State *L)
{
	module(L)
	[(
		class_<ScriptWallmarksManager>("ScriptWallmarksManager")
		.def(constructor<>())
		.def("place", (void (ScriptWallmarksManager::*)(Fvector, Fvector, float, float, LPCSTR, CScriptGameObject*, float))(&ScriptWallmarksManager::PlaceWallmark))
		.def("place", (void (ScriptWallmarksManager::*)(Fvector, Fvector, float, float, LPCSTR, CScriptGameObject*, float, bool))(&ScriptWallmarksManager::PlaceWallmark))

		// demonized: add user defined rotation to wallmark
		.def("place", (void (ScriptWallmarksManager::*)(Fvector, Fvector, float, float, LPCSTR, CScriptGameObject*, float, float))(&ScriptWallmarksManager::PlaceWallmark))

		.def("place_skeleton", &ScriptWallmarksManager::PlaceSkeletonWallmark),

		def("wallmarks_manager", &GetManager)
	)];
}