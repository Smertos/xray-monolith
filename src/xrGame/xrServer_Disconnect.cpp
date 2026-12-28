#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base21;
import xr.game.main60;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "xrServer.h"
#include "file_transfer.h"
#include "screenshot_server.h"
#endif

void xrServer::Disconnect()
{
	if (m_file_transfers)
	{
		deinitialize_screenshot_proxies();
		xr_delete(m_file_transfers);
	}

	IPureServer::Disconnect();
	SLS_Clear();
	xr_delete(game);
}
