#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base41;
import xr.game.main.leaf22;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "script_sound_info.h"
#include "script_game_object.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CScriptSoundInfo::script_register(lua_State* L)
{
	module(L)
	[
		class_<CScriptSoundInfo>("SoundInfo")
		.def_readwrite("who", &CScriptSoundInfo::who)
		.def_readwrite("danger", &CScriptSoundInfo::dangerous)
		.def_readwrite("position", &CScriptSoundInfo::position)
		.def_readwrite("power", &CScriptSoundInfo::power)
		.def_readwrite("time", &CScriptSoundInfo::time)
	];
}
