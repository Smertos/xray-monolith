#pragma once

#include "PlatformRuntime.h"

namespace xray
{
namespace platform
{
class Win32PlatformRuntime
{
public:
    bool create_main_window(const WindowCreateDesc& desc);
    void attach_existing_window(HWND window);

    NativeHandle native_handle(NativeHandleKind kind) const;

    bool update_client_bounds(u32& client_width, u32& client_height, RECT* screen_rect = nullptr) const;
    bool set_cursor_mode(CursorMode mode, u32& client_width, u32& client_height) const;
    void set_window_bounds(DWORD style, int x, int y, u32 width, u32 height) const;
    void activate_window() const;

private:
    HINSTANCE m_instance = nullptr;
    HWND m_window = nullptr;
};
} // namespace platform
} // namespace xray
