// xrAPI.cpp : Defines the entry point for the DLL application.
//
#ifdef XR_MODULES
#include "xrPrelude.h"
#define XRAPI_API 
import std.compat;
import xr.engine.pure;
#endif

#include "stdafx.h"
#ifndef XR_MODULES
#include "../../Include/xrAPI/xrAPI.h"

#include "../../Include/xrRender/RenderFactory.h"
#endif

XRAPI_API IRender_interface* Render = NULL;
XRAPI_API IRenderFactory* RenderFactory = NULL;
XRAPI_API CDUInterface* DU = NULL;
XRAPI_API xr_token* vid_mode_token = NULL;
XRAPI_API IUIRender* UIRender = NULL;
//XRAPI_API CSound_manager_interface*	Sound = NULL;
XRAPI_API CGameMtlLibrary* PGMLib = NULL;
XRAPI_API IDebugRender*	DRender = NULL;

/*
// This is an example of an exported variable
XRAPI_API int nxrAPI=0;

// This is an example of an exported function.
XRAPI_API int fnxrAPI(void)
{
	return 42;
}

// This is the constructor of a class that has been exported.
// see xrAPI.h for the class definition
CxrAPI::CxrAPI()
{
	return;
}
*/
