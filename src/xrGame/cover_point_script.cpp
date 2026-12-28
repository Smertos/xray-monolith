////////////////////////////////////////////////////////////////////////////
//	Module 		: cover_point_script.cpp
//	Created 	: 24.03.2004
//  Modified 	: 24.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Cover point class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.common7;
import xr.game.main35;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "cover_point.h"
#endif

using namespace luabind;

bool CCoverPoint__is_smart_cover(CCoverPoint const* cover)
{
	return (cover->m_is_smart_cover);
}

#pragma optimize("s",on)
void CCoverPoint::script_register(lua_State* L)
{
	module(L)
	[
		class_<CCoverPoint>("cover_point")
		.def("position", &CCoverPoint::position)
		.def("level_vertex_id", &CCoverPoint::level_vertex_id)
		.def("is_smart_cover", &CCoverPoint__is_smart_cover)
	];
}
