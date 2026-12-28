#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.game.base16;
import xr.game.base17;
import xr.game.base21;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "xrServer.h"
#include "xrMessages.h"
#include "xrServer_Objects.h"
#endif

void xrServer::SLS_Save(IWriter& fs)
{
	// Generate spawn+update
	NET_Packet P;
	u32 position;
	xrS_entities::iterator I = entities.begin(), E = entities.end();
	for (u32 C = 0; I != E; ++I, ++C)
	{
		CSE_Abstract* E = I->second;

		fs.open_chunk(C);

		// Spawn
		E->Spawn_Write(P,TRUE);
		fs.w_u16(u16(P.B.count));
		fs.w(P.B.data, P.B.count);

		// Update
		P.w_begin(M_UPDATE);
		P.w_u16(E->ID);
		P.w_chunk_open8(position);
		E->UPDATE_Write(P);
		P.w_chunk_close8(position);

		fs.w_u16(u16(P.B.count));
		fs.w(P.B.data, P.B.count);

		fs.close_chunk();
	}
}
