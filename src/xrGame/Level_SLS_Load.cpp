#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base22;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "Level.h"
#endif

void CLevel::net_Load(LPCSTR name) // Game Load
{
}
