////////////////////////////////////////////////////////////////////////////
//	Module 		: rat_state_base.cpp
//	Created 	: 31.08.2007
//  Modified 	: 31.08.2007
//	Author		: Dmitriy Iassenev
//	Description : rat state base class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.monsters7;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "rat_state_base.h"
#endif

void rat_state_base::construct(CAI_Rat* object)
{
	VERIFY(object);
	m_object = object;
}
