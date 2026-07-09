#include "stdafx.h"
#include "resource.h"
#include "Device_cursor.h"
#include "Win32PlatformRuntime.h"

extern LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

namespace xray
{
namespace platform
{
namespace
{
constexpr LPCSTR kMainWindowClass = "_XRAY_1.5";
constexpr DWORD kInitialWindowStyle = WS_BORDER | WS_DLGFRAME;
}

bool Win32PlatformRuntime::create_main_window(const WindowCreateDesc& desc)
{
    m_instance = reinterpret_cast<HINSTANCE>(GetModuleHandle(0));

    Debug.record_win32_resource_context("LoadIcon", "xrEngine", "ICON", IDI_ICON1);
    HICON const windowIcon = LoadIcon(m_instance, MAKEINTRESOURCE(IDI_ICON1));
    if (!windowIcon)
    {
        DWORD const error = GetLastError();
        Msg("! Win32 resource load failed: %s error=%lu message=%s", Debug.win32_resource_context(), error,
            Debug.error2string(error));
    }

    WNDCLASS wndClass = {
        0, WndProc, 0, 0, m_instance,
        windowIcon,
        LoadCursor(NULL, IDC_ARROW),
        reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)),
        NULL, kMainWindowClass
    };
    RegisterClass(&wndClass);

    RECT rc;
    SetRect(&rc, 0, 0, desc.width, desc.height);
    AdjustWindowRect(&rc, kInitialWindowStyle, FALSE);

    m_window = CreateWindowEx(
        desc.topmost ? WS_EX_TOPMOST : 0,
        kMainWindowClass,
        desc.title,
        kInitialWindowStyle,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rc.right - rc.left,
        rc.bottom - rc.top,
        0L,
        0,
        m_instance,
        0L);

    return m_window != nullptr;
}

void Win32PlatformRuntime::attach_existing_window(HWND window)
{
    m_window = window;
    if (!m_instance)
        m_instance = reinterpret_cast<HINSTANCE>(GetModuleHandle(0));
}

NativeHandle Win32PlatformRuntime::native_handle(NativeHandleKind kind) const
{
    switch (kind)
    {
    case NativeHandleKind::Win32Hwnd:
        return { kind, m_window };
    case NativeHandleKind::Win32Hinstance:
        return { kind, m_instance };
    case NativeHandleKind::Win32Hdc:
        return { kind, nullptr };
    }

    return { kind, nullptr };
}

bool Win32PlatformRuntime::update_client_bounds(u32& client_width, u32& client_height, RECT* screen_rect) const
{
    return xr_cursor::UpdateClientBounds(m_window, client_width, client_height, screen_rect);
}

bool Win32PlatformRuntime::set_cursor_mode(CursorMode mode, u32& client_width, u32& client_height) const
{
    switch (mode)
    {
    case CursorMode::Normal:
        return ClipCursor(NULL) != FALSE;
    case CursorMode::ConfinedToWindow:
        return xr_cursor::ClipCursorToClient(m_window, client_width, client_height);
    }

    return false;
}

void Win32PlatformRuntime::set_window_bounds(DWORD style, int x, int y, u32 width, u32 height) const
{
    SetWindowLongPtr(m_window, GWL_STYLE, style);
    SetWindowPos(m_window, HWND_TOP, x, y, width, height, SWP_FRAMECHANGED);
}

void Win32PlatformRuntime::activate_window() const
{
    SetActiveWindow(m_window);
}
} // namespace platform
} // namespace xray
