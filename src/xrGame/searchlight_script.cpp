#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base2;
import xr.game.base41;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif

#ifdef PROJECTOR_NEW
#ifndef XR_MODULES
#include "searchlight.h"
#include "pch_script.h"
#include "alife_space.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CProjector::script_register(lua_State* L)
{
	module(L)
	[
		class_<CProjector, CGameObject>("CProjector")
		.def(constructor<>())
		.enum_("projector_enum")
		[(
			value("eActive", int(CProjector::eActive)),
			value("eSwitch", int(CProjector::eSwitch)),
			value("eDesiredPos", int(CProjector::eDesiredPos)),
			value("eDesiredDir", int(CProjector::eDesiredDir)),
			value("eDesiredAng", int(CProjector::eDesiredAng))
		)]
		.def("Action", &CProjector::Action)
		.def("SetParam", &CProjector::SetParam)
	];
}
#endif