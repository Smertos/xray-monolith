#pragma once

#include "PlatformRuntime.h"

struct SDL_Window;

namespace xray
{
namespace platform
{
class SdlPlatformRuntime
{
public:
    ~SdlPlatformRuntime();

    bool create_main_window(const WindowCreateDesc& desc);
    NativeWindowHandle native_window_handle() const;

    bool poll_event(PlatformEvent& event);

    bool update_client_bounds(u32& client_width, u32& client_height) const;
    bool set_cursor_mode(CursorMode mode, u32& client_width, u32& client_height) const;
    bool set_cursor_visible(bool visible) const;
    void set_window_bounds(WindowMode mode, int x, int y, u32 width, u32 height) const;
    void activate_window() const;
    bool is_minimized() const;

private:
    SDL_Window* m_window = nullptr;
};
} // namespace platform
} // namespace xray
