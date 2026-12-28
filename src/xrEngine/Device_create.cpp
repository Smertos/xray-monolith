#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#define CHK_DX(a) a
#define bDebug 0
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine3;
import xr.engine5;
import xr.r52;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif

//#include "resourcemanager.h"
#ifndef XR_MODULES
#include "../Include/xrRender/DrawUtils.h"
#endif
//#include "xr_effgamma.h"
#ifndef XR_MODULES
#include "Render.h"
#endif
#include "dedicated_server_only.h"
#ifndef XR_MODULES
#include "../xrCDB/xrXRC.h"
#endif
#ifdef STATIC_RENDERER_R5
#ifndef XR_MODULES
#include "../Layers/xrRenderPC_R5/R5RenderDeviceRender.h"
#endif
#include <functional>
#endif

//#include "securom_api.h"

extern XRCDB_API BOOL* cdb_bDebug;

void SetupGPU(IRenderDeviceRender* pRender)
{
	// Command line
	char* lpCmdLine = Core.Params;

	BOOL bForceGPU_SW;
	BOOL bForceGPU_NonPure;
	BOOL bForceGPU_REF;

	if (strstr(lpCmdLine, "-gpu_sw") != NULL) bForceGPU_SW = TRUE;
	else bForceGPU_SW = FALSE;
	if (strstr(lpCmdLine, "-gpu_nopure") != NULL) bForceGPU_NonPure = TRUE;
	else bForceGPU_NonPure = FALSE;
	if (strstr(lpCmdLine, "-gpu_ref") != NULL) bForceGPU_REF = TRUE;
	else bForceGPU_REF = FALSE;

	pRender->SetupGPU(bForceGPU_SW, bForceGPU_NonPure, bForceGPU_REF);
}

void CRenderDevice::_SetupStates()
{
	// General Render States
	mView.identity();
	mProject.identity();
	mFullTransform.identity();
	vCameraPosition.set(0, 0, 0);
	vCameraDirection.set(0, 0, 1);
	vCameraTop.set(0, 1, 0);
	vCameraRight.set(1, 0, 0);

	m_pRender->SetupStates();

	/*
	HW.Caps.Update ();
	for (u32 i=0; i<HW.Caps.raster.dwStages; i++) {
	float fBias = -.5f ;
	CHK_DX(HW.pDevice->SetSamplerState ( i, D3DSAMP_MAXANISOTROPY, 4 ));
	CHK_DX(HW.pDevice->SetSamplerState ( i, D3DSAMP_MIPMAPLODBIAS, *((LPDWORD) (&fBias))));
	CHK_DX(HW.pDevice->SetSamplerState ( i, D3DSAMP_MINFILTER, D3DTEXF_LINEAR ));
	CHK_DX(HW.pDevice->SetSamplerState ( i, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR ));
	CHK_DX(HW.pDevice->SetSamplerState ( i, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR ));
	}
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_DITHERENABLE, TRUE ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_COLORVERTEX, TRUE ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_ZENABLE, TRUE ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_SHADEMODE, D3DSHADE_GOURAUD ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_CULLMODE, D3DCULL_CCW ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_ALPHAFUNC, D3DCMP_GREATER ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_LOCALVIEWER, TRUE ));

	CHK_DX(HW.pDevice->SetRenderState( D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_MATERIAL ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_SPECULARMATERIALSOURCE,D3DMCS_MATERIAL ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_MATERIAL ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_EMISSIVEMATERIALSOURCE,D3DMCS_COLOR1 ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_MULTISAMPLEANTIALIAS, FALSE ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_NORMALIZENORMALS, TRUE ));

	if (psDeviceFlags.test(rsWireframe)) { CHK_DX(HW.pDevice->SetRenderState( D3DRS_FILLMODE, D3DFILL_WIREFRAME )); }
	else { CHK_DX(HW.pDevice->SetRenderState( D3DRS_FILLMODE, D3DFILL_SOLID )); }

	// ******************** Fog parameters
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGCOLOR, 0 ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_RANGEFOGENABLE, FALSE ));
	if (HW.Caps.bTableFog) {
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGTABLEMODE, D3DFOG_LINEAR ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGVERTEXMODE, D3DFOG_NONE ));
	} else {
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGTABLEMODE, D3DFOG_NONE ));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR ));
	}
	*/
}

/*
void CRenderDevice::_Create (LPCSTR shName)
{
Memory.mem_compact ();

// after creation
b_is_Ready = TRUE;
_SetupStates ();

// Signal everyone - device created
RCache.OnDeviceCreate ();
Gamma.Update ();
Resources->OnDeviceCreate (shName);
::Render->create ();
Statistic->OnDeviceCreate ();

#ifndef DEDICATED_SERVER
m_WireShader.create ("editor\\wire");
m_SelectionShader.create ("editor\\selection");

DU.OnDeviceCreate ();
#endif

dwFrame = 0;
}
*/

void CRenderDevice::_Create(LPCSTR shName)
{
	Memory.mem_compact();

	// after creation
	b_is_Ready = TRUE;
	_SetupStates();

	m_pRender->OnDeviceCreate(shName);
#ifndef STATIC_RENDERER_R5
	m_imgui.OnDeviceCreate();
#endif
	dwFrame = 0;
}

/*
void CRenderDevice::Create ()
{
if (b_is_Ready) return; // prevent double call
Statistic = xr_new<CStats>();
Log ("Starting RENDER device...");

#ifdef _EDITOR
psCurrentVidMode[0] = dwWidth;
psCurrentVidMode[1] = dwHeight;
#endif

HW.CreateDevice (m_hWnd);
dwWidth = HW.DevPP.BackBufferWidth ;
dwHeight = HW.DevPP.BackBufferHeight ;
fWidth_2 = float(dwWidth/2) ;
fHeight_2 = float(dwHeight/2) ;
fFOV = 90.f;
fASPECT = 1.f;

string_path fname;
FS.update_path (fname,"$game_data$","shaders.xr");

//////////////////////////////////////////////////////////////////////////
Resources = xr_new<CResourceManager> ();
_Create (fname);

PreCache (0);
}
*/

void CRenderDevice::ConnectToRender()
{
	if (!m_pRender)
#ifdef STATIC_RENDERER_R5
		m_pRender = xr_new<R5RenderDeviceRender>(std::ref(*m_platform));
#else
		m_pRender = RenderFactory->CreateRenderDeviceRender();
#endif
}

extern u32 g_screenmode;
extern void GetMonitorResolution(u32& horizontal, u32& vertical);
extern void GetMonitorPosition(int& x, int& y);

#ifdef STATIC_RENDERER_R5
// Zero prefers the rate of the desktop.
static float WantedRefreshRate()
{
	return psDeviceFlags.test(rsRefresh60hz) ? 60.0f : 0.0f;
}

static void RequestVideoMode(xray::platform::PlatformRuntime& platform,
	std::optional<xray::platform::WindowPosition> display_point = {})
{
	using xray::platform::WindowMode;
	const WindowMode mode = g_screenmode == 0 ? WindowMode::Windowed :
		g_screenmode == 1 ? WindowMode::Borderless : WindowMode::Fullscreen;
	if (psCurrentVidMode[0] == 0 || psCurrentVidMode[1] == 0)
	{
		const xray::platform::WindowExtent desktop = platform.desktop_resolution();
		psCurrentVidMode[0] = desktop.width ? desktop.width : 1280;
		psCurrentVidMode[1] = desktop.height ? desktop.height : 720;
	}
	platform.request_window({ mode, { psCurrentVidMode[0], psCurrentVidMode[1] }, WantedRefreshRate(), display_point });

	const xray::platform::WindowExtent& pixels = platform.window_state().observed.pixel_size;
	Msg("* Video mode: %s, asked for %ux%u, window has %ux%u",
		mode == WindowMode::Windowed ? "windowed" : mode == WindowMode::Borderless ? "borderless" : "fullscreen",
		psCurrentVidMode[0], psCurrentVidMode[1], pixels.width, pixels.height);
	if (mode == WindowMode::Borderless && pixels != xray::platform::WindowExtent{ psCurrentVidMode[0], psCurrentVidMode[1] })
		Msg("* Borderless uses the desktop resolution; vid_mode applies to windowed and fullscreen");
}

void CRenderDevice::ApplyVideoSettings(bool force)
{
	// Keeps a window that the player resized or moved, unless a setting changed.
	const xray::platform::WindowRequest previous = m_platform->window_state().requested;
	const xray::platform::WindowExtent wanted = { psCurrentVidMode[0], psCurrentVidMode[1] };
	const u32 mode = static_cast<u32>(m_platform->window_state().observed.mode);
	if (force || mode != g_screenmode || previous.pixel_size != wanted ||
		previous.refresh_rate != WantedRefreshRate())
		RequestVideoMode(*m_platform);
	Reset();
}

void CRenderDevice::RefreshVideoModes()
{
	for (xr_token* token = vid_mode_token; token && token->name; ++token)
		xr_free(token->name);
	xr_free(vid_mode_token);

	const auto resolutions = m_platform->display_resolutions();
	vid_mode_token = xr_alloc<xr_token>(static_cast<u32>(resolutions.size() + 1));
	int id = 0;
	for (const xray::platform::WindowExtent& size : resolutions)
	{
		string32 name;
		xr_sprintf(name, sizeof(name), "%ux%u", size.width, size.height);
		vid_mode_token[id].name = xr_strdup(name);
		vid_mode_token[id].id = id;
		++id;
	}
	vid_mode_token[id].name = nullptr;
	vid_mode_token[id].id = -1;
	Msg("* vid_mode: %d resolutions on this display", id);
}
#endif

PROTECT_API void CRenderDevice::Create()
{
	//SECUROM_MARKER_SECURITY_ON(4)

	if (b_is_Ready) return; // prevent double call

#ifdef STATIC_RENDERER_R5
	int monX, monY;
	GetMonitorPosition(monX, monY);
	RequestVideoMode(*m_platform, xray::platform::WindowPosition{ monX, monY });
	RefreshVideoModes();
#else
	u32 w, h;
	GetMonitorResolution(w, h);
	int monX, monY;
	GetMonitorPosition(monX, monY);
	if (psCurrentVidMode[0] == 0 || psCurrentVidMode[1] == 0)
	{
		psCurrentVidMode[0] = w;
		psCurrentVidMode[1] = h;
	}

	xray::platform::WindowMode window_mode;
	if (g_screenmode == 0)
	{
		window_mode = xray::platform::WindowMode::Windowed;
		w = psCurrentVidMode[0];
		h = psCurrentVidMode[1];
	}
	else
	{
		window_mode = xray::platform::WindowMode::Borderless;
	}

	m_platform->request_window({ window_mode, { w, h }, 0.0f, xray::platform::WindowPosition{ monX, monY } });
#endif

	Statistic = xr_new<CStats>();
#ifdef DEBUG
    cdb_clRAY = &Statistic->clRAY; // total: ray-testing
    cdb_clBOX = &Statistic->clBOX; // total: box query
    cdb_clFRUSTUM = &Statistic->clFRUSTUM; // total: frustum query
    cdb_bDebug = &bDebug;
#endif

	if (!m_pRender)
#ifdef STATIC_RENDERER_R5
		m_pRender = xr_new<R5RenderDeviceRender>(std::ref(*m_platform));
#else
		m_pRender = RenderFactory->CreateRenderDeviceRender();
#endif
	SetupGPU(m_pRender);
	Log("Starting RENDER device...");

	fFOV = 90.f;
	fASPECT = 1.f;
	m_pRender->Create(
		m_hWnd,
		dwWidth,
		dwHeight,
		fWidth_2,
		fHeight_2,
#ifdef INGAME_EDITOR
        editor() ? false :
#endif // #ifdef INGAME_EDITOR
		true
	);

#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
	DisableProcessWindowsGhosting();
#endif

	SetCursorMode(xray::platform::CursorMode::ConfinedToWindow);

	string_path fname;
	FS.update_path(fname, "$game_data$", "shaders.xr");

	//////////////////////////////////////////////////////////////////////////
	_Create(fname);

	PreCache(0, false, false);

	//SECUROM_MARKER_SECURITY_OFF(4)
}
