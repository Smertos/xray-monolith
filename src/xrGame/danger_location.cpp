////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_location.cpp
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger location
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main29;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "danger_location.h"
#endif

bool CDangerLocation::useful() const
{
	return (!(Device.dwTimeGlobal > m_level_time + m_interval));
}
