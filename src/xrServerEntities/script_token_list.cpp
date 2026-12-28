////////////////////////////////////////////////////////////////////////////
//	Module 		: script_token_list.cpp
//	Created 	: 21.05.2004
//  Modified 	: 21.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Script token list class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.server3;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "script_token_list.h"
#endif

CScriptTokenList::~CScriptTokenList()
{
	iterator I = tokens().begin();
	iterator E = tokens().end();
	for (; I != E; ++I)
		xr_free((*I).name);
}
