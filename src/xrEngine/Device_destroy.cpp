#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.cdb4;
import xr.core;
import xr.engine12;
import xr.engine13;
import xr.engine14;
import xr.engine22;
import xr.engine3;
import xr.engine5;
#endif
#ifndef XR_MODULES
#include "stdafx.h"

#include "../Include/xrRender/DrawUtils.h"
#include "Render.h"
#include "IGame_Persistent.h"
#include "XR_IOConsole.h"
#include "MonitorList.h"
#endif
#ifdef STATIC_RENDERER_R5
#ifndef XR_MODULES
#include "../xrCDB/ISpatial.h"
#endif
#endif

void CRenderDevice::_Destroy(BOOL bKeepTextures)
{
#ifndef STATIC_RENDERER_R5
	DU->OnDeviceDestroy();
#endif

	// before destroy
	b_is_Ready = FALSE;
	Statistic->OnDeviceDestroy();
#ifndef STATIC_RENDERER_R5
	m_imgui.OnDeviceDestroy();
	::Render->destroy();
#endif
	m_pRender->OnDeviceDestroy(bKeepTextures);
#ifdef STATIC_RENDERER_R5
	R_ASSERT2(!g_SpatialSpace && !g_SpatialSpacePhysic,
		"R5 spatial databases must be destroyed before render-device teardown continues");
#endif
	//Resources->OnDeviceDestroy (bKeepTextures);
	//RCache.OnDeviceDestroy ();

	Memory.mem_compact();
}

void CRenderDevice::Destroy(void)
{
	if (!b_is_Ready) return;

	Log("Destroying Direct3D...");

	ShowPlatformCursor(true);
	SetCursorMode(xray::platform::CursorMode::Normal);
	m_pRender->ValidateHW();

	_Destroy(FALSE);

#ifdef STATIC_RENDERER_R5
	// R5 factory products must die while the device-owned factory and Vulkan core are still alive.
	xr_delete(Statistic);
#endif

	// real destroy
	m_pRender->DestroyHW();

	//xr_delete (Resources);
	//HW.DestroyDevice ();

	seqRender.R.clear();
	seqAppActivate.R.clear();
	seqAppDeactivate.R.clear();
	seqAppStart.R.clear();
	seqAppEnd.R.clear();
	seqFrame.R.clear();
	seqFrameMT.R.clear();
	seqDeviceReset.R.clear();
	seqParallel.clear();

#ifdef STATIC_RENDERER_R5
	xr_delete(m_pRender);
#else
	RenderFactory->DestroyRenderDeviceRender(m_pRender);
#endif
	m_pRender = 0;
#ifndef STATIC_RENDERER_R5
	xr_delete(Statistic);
#endif
}

#ifndef XR_MODULES
#include "IGame_Level.h"
#include "CustomHUD.h"
#endif
extern bool use_reshade;
extern bool init_reshade();
extern void unregister_reshade();
extern u32 g_screenmode;
extern void GetMonitorResolution(u32& horizontal, u32& vertical);
extern void GetMonitorPosition(int& x, int& y);
extern ENGINE_API u32 psCurrentVidMode[];

void CRenderDevice::Reset(bool precache)
{
#ifndef STATIC_RENDERER_R5
	if (use_reshade)
		unregister_reshade();

	use_reshade = false;
	m_imgui.OnDeviceResetBegin();
#endif

#ifdef STATIC_RENDERER_R5
	// Without a drawable area there is nothing to size. Begin() asks for a reset
	// when the window is back in another size.
	if (m_platform->window_state().observed.minimized || !UpdateWindowClientBounds())
		return;
	refresh_rate = 0;
#endif

	u32 dwWidth_before = dwWidth;
	u32 dwHeight_before = dwHeight;

	ShowPlatformCursor(true);
	u32 tm_start = TimerAsync();

	m_pRender->Reset(m_hWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);

	if (g_pGamePersistent)
		g_pGamePersistent->Environment().bNeed_re_create_env = TRUE;

	_SetupStates();
	if (precache)
		PreCache(20, true, false);
	u32 tm_end = TimerAsync();
	Msg("*** RESET [%d ms]", tm_end - tm_start);

	// TODO: Remove this! It may hide crash
	Memory.mem_compact();

	seqDeviceReset.Process(rp_DeviceReset);

	if (dwWidth_before != dwWidth || dwHeight_before != dwHeight)
		seqResolutionChanged.Process(rp_ScreenResolutionChanged);

#ifndef STATIC_RENDERER_R5
	if (g_screenmode == 1)
	{
		u32 w, h;
		int monX, monY;
		GetMonitorResolution(w, h);
		GetMonitorPosition(monX, monY);
		m_platform->request_window({
			xray::platform::WindowMode::Borderless,
			{ w, h },
			0.0f,
			xray::platform::WindowPosition{ monX, monY },
		});
	}
#endif

#ifndef DEDICATED_SERVER
	ShowPlatformCursor(false);
#endif

#ifndef STATIC_RENDERER_R5
	m_imgui.OnDeviceResetEnd();
	use_reshade = init_reshade();
#endif
}

bool CRenderDevice::ChangeOutputMonitor(HMONITOR hTargetMon)
{
#ifdef STATIC_RENDERER_R5
	(void)hTargetMon;
	Msg("* vid_monitor: live monitor switching is unavailable in R5; deferring change to restart");
	return false;
#else
	static bool s_swap_in_progress = false;
	if (!b_is_Ready)
		return false;
	if (s_swap_in_progress)
		return false;
	if (m_platform->window_state().observed.minimized)
	{
		Msg("* vid_monitor: window is minimised, deferring monitor switch to restart");
		return false;
	}

	if (hTargetMon == GetStartupMonitor())
	{
		Msg("* vid_monitor: already on target monitor, no-op");
		return true;
	}

	struct SwapGuard
	{
		bool& flag;
		SwapGuard(bool& f) : flag(f) { flag = true; }
		~SwapGuard() { flag = false; }
	} guard(s_swap_in_progress);

	if (use_reshade)
		unregister_reshade();
	use_reshade = false;

	m_imgui.OnDeviceResetBegin();
	ShowPlatformCursor(true);

	u32 dwWidth_before  = dwWidth;
	u32 dwHeight_before = dwHeight;

	bool switched = m_pRender->SwitchOutputMonitor(hTargetMon, m_hWnd,
	                                               g_screenmode,
	                                               psCurrentVidMode[0], psCurrentVidMode[1]);

	if (!switched)
	{
		m_imgui.OnDeviceResetEnd();
		ShowPlatformCursor(false);
		use_reshade = init_reshade();
		return false;
	}

	m_pRender->Reset(m_hWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);

	if (g_pGamePersistent)
		g_pGamePersistent->Environment().bNeed_re_create_env = TRUE;

	_SetupStates();
	PreCache(20, true, false);

	seqDeviceReset.Process(rp_DeviceReset);

	if (dwWidth_before != dwWidth || dwHeight_before != dwHeight)
		seqResolutionChanged.Process(rp_ScreenResolutionChanged);

#ifndef DEDICATED_SERVER
	ShowPlatformCursor(false);
#endif

	m_imgui.OnDeviceResetEnd();
	use_reshade = init_reshade();

	Msg("* vid_monitor: live switch succeeded");
	return true;
#endif
}
