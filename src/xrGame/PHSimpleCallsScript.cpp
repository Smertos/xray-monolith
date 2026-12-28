#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf9;
import xr.physics2;
#endif
#ifndef XR_MODULES
#include "pch_script.h"

#include "PHSimpleCalls.h"
#include "../xrPhysics/PhysicsShell.h"
#endif


using namespace luabind;


#pragma optimize("s",on)
void CPHCallOnStepCondition::script_register(lua_State* L)
{
	module(L)
	[
		class_<CPHCallOnStepCondition>("phcondition_callonstep")
		.def("set_step", &CPHCallOnStepCondition::set_step)
		.def("set_steps_interval", &CPHCallOnStepCondition::set_steps_interval)
		.def("set_global_time_ms", (void(CPHCallOnStepCondition::*)(u32))(&CPHCallOnStepCondition::set_global_time))
		.def("set_global_time_s", (void(CPHCallOnStepCondition::*)(float))(&CPHCallOnStepCondition::set_global_time))
		.def("set_time_interval_ms", (void(CPHCallOnStepCondition::*)(u32))(&CPHCallOnStepCondition::set_time_interval))
		.def("set_time_interval_s",
		     (void(CPHCallOnStepCondition::*)(float))(&CPHCallOnStepCondition::set_time_interval))
		.def(constructor<>())
	];
}

void CPHExpireOnStepCondition::script_register(lua_State* L)
{
	module(L)
	[
		class_<CPHExpireOnStepCondition, CPHCallOnStepCondition>("phcondition_expireonstep")
		.def(constructor<>())
	];
}

void CPHConstForceAction::script_register(lua_State* L)
{
	module(L)
	[
		class_<CPHConstForceAction>("phaction_constforce")
		.def(constructor<CPhysicsShell*, const Fvector&>())
	];
}

//(CPhysicsJoint*(CPhysicsShell::*)(u16))(&CPhysicsShell::get_Joint))
//.def("set_gravity",					&CPHWorld::SetGravity),
//.def("add_call",					&CPHWorld::AddCall)
