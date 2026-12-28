#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main70;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif
#pragma hdrstop

#ifndef XR_MODULES
#include "LevelGameDef.h"
#endif

xr_token rpoint_type[] = {
	{"Actor Spawn", rptActorSpawn},
	{"Artefact Spawn", rptArtefactSpawn},
	{"Item Spawn", rptItemSpawn},
	{0, 0}
};
