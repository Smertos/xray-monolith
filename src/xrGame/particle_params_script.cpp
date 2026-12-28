////////////////////////////////////////////////////////////////////////////
//	Module 		: particle_params.cpp
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Particle parameters class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "particle_params.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CParticleParams::script_register(lua_State* L)
{
	module(L)
	[
		class_<CParticleParams>("particle_params")
		.def(constructor<>())
		.def(constructor<const Fvector &>())
		.def(constructor<const Fvector &, const Fvector &>())
		.def(constructor<const Fvector &, const Fvector &, const Fvector &>())
	];
}
