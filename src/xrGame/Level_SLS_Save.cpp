#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.game.base16;
import xr.game.base21;
import xr.game.base22;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "../xrEngine/xrLevel.h"
#include "Level.h"
#include "xrServer.h"
#endif

void CLevel::net_Save(LPCSTR name) // Game Save
{
	if (0 == Server)
	{
		Msg("KERNEL::Can't save game on pure client");
		return;
	}

	// 1. Create stream
	CMemoryWriter fs;

	// 2. Description
	fs.open_chunk(fsSLS_Description);
	fs.w_stringZ(net_SessionName());
	fs.close_chunk();

	// 3. Server state
	fs.open_chunk(fsSLS_ServerState);
	Server->SLS_Save(fs);
	fs.close_chunk();

	// Save it to file
	fs.save_to(name);
}
