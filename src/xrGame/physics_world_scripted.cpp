#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base22;
import xr.game.main.leaf19;
import xr.game.main14;
#endif
#ifndef XR_MODULES
#include "pch_script.h"

#include "physics_world_scripted.h"

#include "Level.h"

#include "PHCommander.h"
#endif

using namespace luabind;


void cphysics_world_scripted::AddCall(CPHCondition* c, CPHAction* a)
{
	Level().ph_commander_physics_worldstep().add_call_threadsafety(c, a);
}


#pragma optimize("s",on)
void cphysics_world_scripted::script_register(lua_State* L)
{
	module(L)
	[
		class_<cphysics_world_scripted>("physics_world")
		.def("set_gravity", &cphysics_world_scripted::SetGravity)
		.def("gravity", &cphysics_world_scripted::Gravity)
		.def("add_call", &cphysics_world_scripted::AddCall)
	];
}
