////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_object_location.cpp
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger object location
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base3;
import xr.game.main.leaf16;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "danger_object_location.h"
#include "GameObject.h"
#endif

const Fvector& CDangerObjectLocation::position() const
{
	return (m_object->Position());
}

bool CDangerObjectLocation::useful() const
{
	return (true);
}

bool CDangerObjectLocation::operator==(const CObject* object) const
{
	return (m_object->ID() == object->ID());
}
