#include "stdafx.h"
#include "SdlPlatformRuntime.h"

#include <SDL3/SDL.h>

namespace xray
{
namespace platform
{
namespace
{
constexpr SDL_WindowFlags kBaseWindowFlags = SDL_WINDOW_HIDDEN;
}

SdlPlatformRuntime::~SdlPlatformRuntime()
{
    if (m_window)
    {
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
    }

    if (SDL_WasInit(SDL_INIT_VIDEO))
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

bool SdlPlatformRuntime::create_main_window(const WindowCreateDesc& desc)
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        Msg("! SDL video init failed: %s", SDL_GetError());
        return false;
    }

    SDL_WindowFlags flags = kBaseWindowFlags;
    if (desc.topmost)
        flags |= SDL_WINDOW_ALWAYS_ON_TOP;

    m_window = SDL_CreateWindow(desc.title, desc.width, desc.height, flags);
    if (!m_window)
    {
        Msg("! SDL window creation failed: %s", SDL_GetError());
        return false;
    }

    SDL_ShowWindow(m_window);
    return true;
}

NativeWindowHandle SdlPlatformRuntime::native_window_handle() const
{
    if (!m_window)
        return {};

#ifdef _WIN32
    SDL_PropertiesID const properties = SDL_GetWindowProperties(m_window);
    return { SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr) };
#else
    return {};
#endif
}

bool SdlPlatformRuntime::poll_event(PlatformEvent& event)
{
    SDL_Event sdl_event;
    while (SDL_PollEvent(&sdl_event))
    {
        switch (sdl_event.type)
        {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            event.type = PlatformEventType::QuitRequested;
            return true;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            event.type = PlatformEventType::FocusGained;
            return true;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            event.type = PlatformEventType::FocusLost;
            return true;
        case SDL_EVENT_WINDOW_MINIMIZED:
            event.type = PlatformEventType::Minimized;
            return true;
        case SDL_EVENT_WINDOW_RESTORED:
            event.type = PlatformEventType::Restored;
            return true;
        case SDL_EVENT_WINDOW_MOVED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            event.type = PlatformEventType::WindowChanged;
            return true;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            event.type = PlatformEventType::DisplayChanged;
            return true;
        case SDL_EVENT_TEXT_INPUT:
            event.type = PlatformEventType::TextInput;
            xr_strcpy(event.text, sizeof(event.text), sdl_event.text.text);
            return true;
        default:
            break;
        }
    }

    return false;
}

bool SdlPlatformRuntime::update_client_bounds(u32& client_width, u32& client_height) const
{
    if (!m_window)
        return false;

    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(m_window, &width, &height))
        return false;

    client_width = width;
    client_height = height;
    return true;
}

bool SdlPlatformRuntime::set_cursor_mode(CursorMode mode, u32&, u32&) const
{
    if (!m_window)
        return false;

    switch (mode)
    {
    case CursorMode::Normal:
        return SDL_SetWindowMouseGrab(m_window, false);
    case CursorMode::ConfinedToWindow:
        return SDL_SetWindowMouseGrab(m_window, true);
    }

    return false;
}

bool SdlPlatformRuntime::set_cursor_visible(bool visible) const
{
    return visible ? SDL_ShowCursor() : SDL_HideCursor();
}

void SdlPlatformRuntime::set_window_bounds(WindowMode mode, int x, int y, u32 width, u32 height) const
{
    if (!m_window)
        return;

    SDL_SetWindowFullscreen(m_window, false);
    SDL_SetWindowBordered(m_window, mode == WindowMode::Windowed);
    SDL_SetWindowPosition(m_window, x, y);
    SDL_SetWindowSize(m_window, width, height);
}

void SdlPlatformRuntime::activate_window() const
{
    if (m_window)
        SDL_RaiseWindow(m_window);
}

bool SdlPlatformRuntime::is_minimized() const
{
    return m_window && ((SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) != 0);
}
} // namespace platform
} // namespace xray
