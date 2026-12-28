#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base35;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif
#include "FryupZone.h"

CFryupZone::CFryupZone()
{
}

CFryupZone::~CFryupZone()
{
}

#ifdef DEBUG
void CFryupZone::OnRender()
{
}
#endif
