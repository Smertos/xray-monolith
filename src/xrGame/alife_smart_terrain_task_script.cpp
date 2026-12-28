////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_smart_terrain_task_script.cpp
//	Created 	: 20.09.2005
//  Modified 	: 20.09.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife smart terrain task
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base14;
import xr.game.base16;
import xr.game.base21;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "alife_smart_terrain_task.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CALifeSmartTerrainTask::script_register(lua_State* L)
{
	module(L)
	[
		class_<CALifeSmartTerrainTask>("CALifeSmartTerrainTask")
		.def(constructor<LPCSTR>())
		.def(constructor<LPCSTR, u32>())
		.def(constructor<GameGraph::_GRAPH_ID, u32>())
		.def("game_vertex_id", &CALifeSmartTerrainTask::game_vertex_id)
		.def("level_vertex_id", &CALifeSmartTerrainTask::level_vertex_id)
		.def("position", &CALifeSmartTerrainTask::position)
	];
}
