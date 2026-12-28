#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.cdb4;
import xr.core;
import xr.engine15;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#include "pure_relcase.h"
#include "xr_object_list.h"
#include "IGame_Level.h"
#endif

pure_relcase::~pure_relcase()
{
	if (g_pGameLevel)
		g_pGameLevel->Objects.relcase_unregister(&m_ID);
}
