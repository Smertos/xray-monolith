////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_cover_location.cpp
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger cover location
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.common7;
import xr.game.main.leaf16;
import xr.game.main35;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "danger_cover_location.h"
#include "cover_point.h"
#endif

const Fvector& CDangerCoverLocation::position() const
{
	return (m_cover->position());
}
