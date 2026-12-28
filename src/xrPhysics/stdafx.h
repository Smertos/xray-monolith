#pragma once

#define	MTL_EXPORT_API
#define ENGINE_API
#define DLL_API		
#define ECORE_API
//#include "../xrEngine/stdafx.h"

#ifndef XR_MODULES
#include "../xrCore/xrCore.h"
#endif

#include "../xrServerEntities/smart_cast.h"
//#include "../xrEngine/pure.h"
//#include "../xrEngine/EngineAPI.h"
//#include "../xrEngine/EventAPI.h"


#ifndef XR_MODULES
#include "../xrCDB/xrCDB.h"
#include "../xrSound/Sound.h"
#endif
//#include "../xrEngine/IGame_Level.h"

#pragma comment( lib, "xrCore.lib"	)

#ifndef XR_MODULES
#include "xrPhysics.h"

#include "../Include/xrAPI/xrAPI.h"
#endif
#ifdef	DEBUG
#include "d3d9types.h"
#endif
//IC IGame_Level &GLevel()
//{
//	VERIFY( g_pGameLevel );
//	return *g_pGameLevel;
//}
class CGameMtlLibrary;
IC CGameMtlLibrary& GMLibrary()
{
	VERIFY(PGMLib);
	return *PGMLib;
}
