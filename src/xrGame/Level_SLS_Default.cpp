#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base21;
import xr.game.base22;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "Level.h"
#include "xrServer.h"
#endif

void CLevel::SLS_Default() // Default/Editor Load
{
	// Signal main actor spawn
	/*
		LPCSTR		s_cmd			= Engine.Params;
		string64	s_name			= "actor";
		if (strstr(s_cmd,"-actor "))	{
			sscanf(strstr(s_cmd,"-actor ")+xr_strlen("-actor "),"%s",s_name);
			ph_world			= xr_new<CPHWorld> ();
			ph_world->Create	();
		}
		g_cl_Spawn			(s_name, -1, 0, 0, 0);
	*/
	if (Server) Server->SLS_Default();
}
