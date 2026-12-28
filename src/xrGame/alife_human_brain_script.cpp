////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_human_brain_script.cpp
//	Created 	: 02.11.2005
//  Modified 	: 02.11.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife human brain class script export
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.server;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "alife_human_brain.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CALifeHumanBrain::script_register(lua_State* L)
{
	module(L)
	[
		class_<CALifeHumanBrain, CALifeMonsterBrain>("CALifeHumanBrain")
	];
}
