////////////////////////////////////////////////////////////////////////////
//	Module 		: script_hit.cpp
//	Created 	: 06.02.2004
//  Modified 	: 24.06.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script hit class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main73;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_hit.h"
#endif

CScriptHit::~CScriptHit()
{
}
