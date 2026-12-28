#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine12;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#include "CustomHUD.h"
#endif

Flags32 psHUD_Flags = {
	HUD_CROSSHAIR_RT | HUD_WEAPON_RT | HUD_WEAPON_RT2 | HUD_CROSSHAIR_DYNAMIC | HUD_CROSSHAIR_RT2 | HUD_DRAW_RT |
	HUD_DRAW_RT2
};

ENGINE_API CCustomHUD* g_hud = NULL;

CCustomHUD::CCustomHUD()
{
	g_hud = this;
	Device.seqResolutionChanged.Add(this);
}

CCustomHUD::~CCustomHUD()
{
	g_hud = NULL;
	Device.seqResolutionChanged.Remove(this);
}
