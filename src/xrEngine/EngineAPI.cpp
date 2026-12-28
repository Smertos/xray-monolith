// EngineAPI.cpp: implementation of the CEngineAPI class.
//
//////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine2;
#endif

#ifndef XR_MODULES
#include "stdafx.h"
#include "EngineAPI.h"
#include "../xrCDB/xrXRC.h"
#endif

//#include "securom_api.h"

//#define STATIC_RENDERER_R4

extern xr_token* vid_quality_token;
#ifdef STATIC_RENDERER_R5
extern void xrRender_initconsole();
#endif

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

void __cdecl dummy_render_entry(void)
{
};

// xrSound
// libogg_static.lib;libvorbis_static.lib;libvorbisfile_static.lib;OpenAL32.lib
// xrPhysics
// libvorbisfile_static.lib;libogg_static.lib;OpenAL32.lib
// xrNetServer
// Ws2_32.lib;dxerr.lib
// xrEngine
// vfw32.lib;libogg_static.lib;libtheora_static.lib
// xrRenderR4
// dxguid.lib;d3dx11.lib;D3DCompiler.lib;d3d11.lib;dxgi.lib;nvapi.lib;dxerr.lib;d3d10.lib
// OpenAL32
// version.lib;winmm.lib

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "vfw32.lib")
#pragma comment(lib, "nvapi.lib")

#if !defined(STATIC_RENDERER_R4) && !defined(STATIC_RENDERER_R5)
	#error Select one renderer
#endif

#ifdef STATIC_RENDERER_R4
	#pragma comment(lib, "xrRender_R4.lib")
	#pragma comment(lib, "dxguid.lib")
	#pragma comment(lib, "d3dx11.lib")
	#pragma comment(lib, "D3DCompiler.lib")
	#pragma comment(lib, "d3d11.lib")
	#pragma comment(lib, "dxgi.lib")
	#pragma comment(lib, "d3d10.lib")
#endif

#if defined(STATIC_RENDERER_R4) && defined(STATIC_RENDERER_R5)
	#error Only one renderer can be selected at once
#endif

CEngineAPI::CEngineAPI()
{
	//hGame = 0;
	//hRender = 0;
	hTuner = 0;
	pCreate = 0;
	pDestroy = 0;
	tune_pause = dummy_render_entry;
	tune_resume = dummy_render_entry;
}

CEngineAPI::~CEngineAPI()
{
	// destroy quality token here
	if (vid_quality_token)
	{
		xr_free(vid_quality_token);
		vid_quality_token = NULL;
	}
}

extern u32 renderer_value; //con cmd
ENGINE_API int g_current_renderer = 0;

ENGINE_API bool is_enough_address_space_available()
{
	return true; // we are on 64 bit, so it's always true
	//SYSTEM_INFO system_info;
	//    GetSystemInfo(&system_info);
	//    return (*(u32*)&system_info.lpMaximumApplicationAddress) > 0x90000000;
}

#ifndef DEDICATED_SERVER

extern BOOL DllMainXrRenderR4(HANDLE hModule, DWORD ul_reason_for_call, LPVOID lpReserved);

#ifdef STATIC_RENDERER_R4
	#define DLL_MAIN_RENDERER DllMainXrRenderR4
#endif

void CEngineAPI::InitializeNotDedicated()
{
	LPCSTR r4_name = "xrRender_R4.dll";
#ifdef STATIC_RENDERER_R4
	//if (psDeviceFlags.test(rsR4))
    {
        // try to initialize R4
		psDeviceFlags.set(rsR2, FALSE);
		psDeviceFlags.set(rsR3, FALSE);
		Log("Loading DLL:", r4_name);
		DllMainXrRenderR4(NULL, DLL_PROCESS_ATTACH, NULL);
        //hRender = LoadLibrary(r4_name);
	//if (0 == hRender)
	//{
	//    // try to load R1
	//    Msg("! ...Failed - incompatible hardware/pre-Vista OS.");
	//    psDeviceFlags.set(rsR2, TRUE);
        //}
		g_current_renderer = 0;
    }
#endif

#ifdef STATIC_RENDERER_R5
	Log("Loading renderer_r5 (XRAY_R5_V1)");
	psDeviceFlags.set(rsR2, FALSE);
	psDeviceFlags.set(rsR3, FALSE);
	psDeviceFlags.set(rsR4, FALSE);
	g_current_renderer = 5;
#endif
}
#endif // DEDICATED_SERVER

extern BOOL DllMainXrGame(HANDLE hModule, u32 ul_reason_for_call, LPVOID lpReserved);

extern "C"
DLL_Pure* __cdecl xrFactory_Create(CLASS_ID clsid);
extern "C"
void __cdecl xrFactory_Destroy(DLL_Pure* O);


void CEngineAPI::Initialize(void)
{
	//////////////////////////////////////////////////////////////////////////
	// render
#ifndef DEDICATED_SERVER
	InitializeNotDedicated();
#endif // DEDICATED_SERVER

	Device.ConnectToRender();

	// game
	{
		LPCSTR g_name = "xrGame.dll";
		Log("Loading DLL:", g_name);
		//hGame = LoadLibrary(g_name);
		DllMainXrGame(NULL, DLL_PROCESS_ATTACH, NULL);
		//if (0 == hGame) R_CHK(GetLastError());
		//R_ASSERT2(hGame, "Game DLL raised exception during loading or there is no game DLL at all");
		//pCreate = (Factory_Create*)GetProcAddress(hGame, "xrFactory_Create");
		pCreate = xrFactory_Create;
		R_ASSERT(pCreate);
		//pDestroy = (Factory_Destroy*)GetProcAddress(hGame, "xrFactory_Destroy");
		pDestroy = xrFactory_Destroy;
		R_ASSERT(pDestroy);
	}

	//////////////////////////////////////////////////////////////////////////
	// vTune
	tune_enabled = FALSE;
	if (strstr(Core.Params, "-tune"))
	{
#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
		LPCSTR g_name = "vTuneAPI.dll";
		Log("Loading DLL:", g_name);
		hTuner = LoadLibrary(g_name);
		if (0 == hTuner)
			R_CHK(GetLastError());
		R_ASSERT2(hTuner, "Intel vTune is not installed");
		tune_enabled = TRUE;
		tune_pause = (VTPause*)GetProcAddress(hTuner, "VTPause");
		R_ASSERT(tune_pause);
		tune_resume = (VTResume*)GetProcAddress(hTuner, "VTResume");
		R_ASSERT(tune_resume);
#else
		Msg("! Intel vTune integration is unavailable in the native Linux build");
#endif
	}
}

void CEngineAPI::Destroy(void)
{
	//if (hGame) { FreeLibrary(hGame); hGame = 0; }
	DllMainXrGame(NULL, DLL_PROCESS_DETACH, NULL);
	//if (hRender) { FreeLibrary(hRender); hRender = 0; }
#ifndef STATIC_RENDERER_R5
	DLL_MAIN_RENDERER(NULL, DLL_PROCESS_DETACH, NULL);
#endif
	pCreate = 0;
	pDestroy = 0;
	Engine.Event._destroy();
	XRC.r_clear_compact();
}

extern "C" {
typedef bool /*_declspec(dllexport)*/ SupportsDX11RenderingREF();
};

extern "C" {
#ifdef STATIC_RENDERER_R4
	bool /*_declspec(dllexport)*/ SupportsDX11Rendering();
#endif
};

void CEngineAPI::CreateRendererList()
{
#ifdef DEDICATED_SERVER

    vid_quality_token = xr_alloc<xr_token>(2);

    vid_quality_token[0].id = 0;
    vid_quality_token[0].name = xr_strdup("renderer_r1");

    vid_quality_token[1].id = -1;
    vid_quality_token[1].name = NULL;

#else
	// TODO: ask renderers if they are supported!
	if (vid_quality_token != NULL) return;
	bool bSupports_r4 = false;

	LPCSTR r4_name = "xrRender_R4.dll";

	if (strstr(Core.Params, "-perfhud_hack"))
	{
		bSupports_r4 = true;
	}
	else
	{


#ifdef STATIC_RENDERER_R4
		// try to initialize R4
        Log("Loading DLL:", r4_name);
        // Hide "d3d10.dll not found" message box for XP
        SetErrorMode(SEM_FAILCRITICALERRORS);
        //hRender = LoadLibrary(r4_name);
		DllMainXrRenderR4(NULL, DLL_PROCESS_ATTACH, NULL);
        // Restore error handling
        SetErrorMode(0);
        //if (hRender)
        {
            //SupportsDX11RenderingREF* test_dx11_rendering = (SupportsDX11RenderingREF*)GetProcAddress(hRender, "SupportsDX11Rendering");
            SupportsDX11RenderingREF* test_dx11_rendering = SupportsDX11Rendering;
            R_ASSERT(test_dx11_rendering);
            bSupports_r4 = test_dx11_rendering();
            //FreeLibrary(hRender);
        }
#endif
	}

	//hRender = 0;
	bool proceed = true;
	xr_vector<LPCSTR> _tmp;
#ifdef STATIC_RENDERER_R4
	if (proceed &= bSupports_r4, proceed)
        _tmp.push_back("renderer_r4");
#endif
#ifdef STATIC_RENDERER_R5
	xrRender_initconsole();
	_tmp.push_back("renderer_r5");
#endif

	R_ASSERT2(_tmp.size() != 0, "No valid renderer found, please use a render system that's supported by your PC");

	u32 _cnt = _tmp.size() + 1;
	vid_quality_token = xr_alloc<xr_token>(_cnt);

	vid_quality_token[_cnt - 1].id = -1;
	vid_quality_token[_cnt - 1].name = NULL;

	//#ifdef DEBUG
	Msg("Available render modes[%d]:", _tmp.size());
	//#endif // DEBUG
	for (u32 i = 0; i < _tmp.size(); ++i)
	{
		vid_quality_token[i].id = i;
		vid_quality_token[i].name = _tmp[i];
		//#ifdef DEBUG
		Msg("[%s]", _tmp[i]);
		//#endif // DEBUG
	}
#endif //#ifndef DEDICATED_SERVER
}
