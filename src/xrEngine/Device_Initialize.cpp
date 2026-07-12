#include "stdafx.h"
#include "dedicated_server_only.h"
#include "Platform/SdlPlatformRuntime.h"
#include "Platform/EnginePlatformMouse.h"

#ifdef INGAME_EDITOR
# include "../include/editor/ide.hpp"
# include "engine_impl.hpp"
#endif // #ifdef INGAME_EDITOR

namespace xray
{
namespace platform
{
namespace
{
PlatformRuntime* g_engine_platform_runtime = nullptr;
}

bool main_window_cursor_position(WindowPosition& position)
{
	return g_engine_platform_runtime && g_engine_platform_runtime->cursor_position(position);
}

bool warp_main_window_cursor(WindowPosition position)
{
	return g_engine_platform_runtime && g_engine_platform_runtime->warp_cursor(position);
}

void activate_main_window()
{
	if (g_engine_platform_runtime)
		g_engine_platform_runtime->activate_window();
}

namespace detail
{
void bind_engine_platform_runtime(PlatformRuntime* runtime)
{
	g_engine_platform_runtime = runtime;
}
} // namespace detail
} // namespace platform
} // namespace xray

#ifdef INGAME_EDITOR
void CRenderDevice::initialize_editor()
{
    m_editor_module = LoadLibrary("editor.dll");
    if (!m_editor_module)
    {
        Msg("! cannot load library \"editor.dll\"");
        return;
    }

    m_editor_initialize = (initialize_function_ptr)GetProcAddress(m_editor_module, "initialize");
    VERIFY(m_editor_initialize);

    m_editor_finalize = (finalize_function_ptr)GetProcAddress(m_editor_module, "finalize");
    VERIFY(m_editor_finalize);

    m_engine = xr_new<engine_impl>();
    m_editor_initialize(m_editor, m_engine);
    VERIFY(m_editor);

    m_hWnd = m_editor->view_handle();
    VERIFY(m_hWnd != INVALID_HANDLE_VALUE);
}
#endif // #ifdef INGAME_EDITOR

void CRenderDevice::SetCursorMode(xray::platform::CursorMode mode)
{
	if (m_platform)
		m_platform->set_cursor_mode(mode);
}

xray::platform::CursorMode CRenderDevice::RequestedCursorMode() const
{
	return m_platform ? m_platform->requested_cursor_mode() : xray::platform::CursorMode::Normal;
}

void CRenderDevice::ShowPlatformCursor(bool visible)
{
	if (m_platform)
		m_platform->set_cursor_visible(visible);
}

bool CRenderDevice::UpdateWindowClientBounds()
{
	if (!m_platform)
		return false;

	xray::platform::WindowExtent const& pixels = m_platform->window_state().observed.pixel_size;
	if (pixels.width == 0 || pixels.height == 0)
		return false;

	clientWidth = pixels.width;
	clientHeight = pixels.height;
	return true;
}

PROTECT_API void CRenderDevice::Initialize()
{
	Log("Initializing Engine...");
	TimerGlobal.Start();
	TimerMM.Start();
	m_platform = xray::platform::create_sdl_platform_runtime();
	R_ASSERT(m_platform);
	xray::platform::detail::bind_engine_platform_runtime(m_platform.get());

#ifdef INGAME_EDITOR
    if (strstr(Core.Params, "-editor"))
        initialize_editor();
#endif // #ifdef INGAME_EDITOR

	// Unless a substitute hWnd has been specified, create a window to render into
	if (m_hWnd == NULL)
	{
		xray::platform::WindowCreateDesc window_desc = {
			"S.T.A.L.K.E.R.: Anomaly",
			640,
			480,
			true,
#ifdef STATIC_RENDERER_R5
			xray::platform::WindowGraphicsCapability::Vulkan
#else
			xray::platform::WindowGraphicsCapability::None
#endif
		};
		R_ASSERT(m_platform->create_main_window(window_desc));
#ifndef STATIC_RENDERER_R5
		m_hWnd = static_cast<HWND>(xray::platform::win32_native_window_handle(*m_platform));
		R_ASSERT2(m_hWnd != NULL, "SDL must expose the Win32 native window handle required by the DX renderer.");
#endif
		R_ASSERT(UpdateWindowClientBounds());
	}
	else
	{
		R_ASSERT2(false, "External editor windows are not supported by the SDL platform runtime yet.");
	}

	/*
	if (strstr(lpCmdLine,"-gpu_sw")!=NULL) HW.Caps.bForceGPU_SW = TRUE;
	else HW.Caps.bForceGPU_SW = FALSE;
	if (strstr(lpCmdLine,"-gpu_nopure")!=NULL) HW.Caps.bForceGPU_NonPure = TRUE;
	else HW.Caps.bForceGPU_NonPure = FALSE;
	if (strstr(lpCmdLine,"-gpu_ref")!=NULL) HW.Caps.bForceGPU_REF = TRUE;
	else HW.Caps.bForceGPU_REF = FALSE;
	*/

#ifndef STATIC_RENDERER_R5
	Device.seqAppStart.Add(&m_imgui);
	Device.seqAppEnd.Add(&m_imgui);
#endif
}
