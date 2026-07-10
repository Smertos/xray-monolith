#include "stdafx.h"
#include "SdlPlatformRuntime.h"

#include "../../xrPlatformRuntime/PlatformRuntimeBackend.h"

#include <SDL3/SDL.h>

#include <deque>
#include <limits>
#include <utility>

namespace xray
{
namespace platform
{
namespace
{
constexpr SDL_WindowFlags kBaseWindowFlags = SDL_WINDOW_HIDDEN;

bool fits_sdl_dimension(std::uint32_t value)
{
    return value <= static_cast<std::uint32_t>(std::numeric_limits<int>::max());
}

class SdlPlatformRuntimeBackend final : public detail::PlatformRuntimeBackend
{
public:
    ~SdlPlatformRuntimeBackend() override
    {
        if (m_window)
        {
            SDL_DestroyWindow(m_window);
            m_window = nullptr;
        }

        if (SDL_WasInit(SDL_INIT_VIDEO))
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    bool create_main_window(WindowCreateDesc const& desc, WindowObservedState& observed) override
    {
        if (!fits_sdl_dimension(desc.width) || !fits_sdl_dimension(desc.height))
        {
            Msg("! SDL window dimensions exceed the platform range");
            return false;
        }

        if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        {
            Msg("! SDL video init failed: %s", SDL_GetError());
            return false;
        }

        SDL_WindowFlags flags = kBaseWindowFlags;
        if (desc.topmost)
            flags |= SDL_WINDOW_ALWAYS_ON_TOP;

        m_window = SDL_CreateWindow(
            desc.title,
            static_cast<int>(desc.width),
            static_cast<int>(desc.height),
            flags);
        if (!m_window)
        {
            Msg("! SDL window creation failed: %s", SDL_GetError());
            return false;
        }

        if (!SDL_ShowWindow(m_window))
        {
            Msg("! SDL window show failed: %s", SDL_GetError());
            return false;
        }

        if (!query_window_state(observed))
        {
            Msg("! SDL initial window-state query failed: %s", SDL_GetError());
            return false;
        }

        return true;
    }

    bool request_window(WindowRequest const& request) override
    {
        if (!m_window || !fits_sdl_dimension(request.logical_size.width) ||
            !fits_sdl_dimension(request.logical_size.height))
        {
            return false;
        }

        bool success = SDL_SetWindowFullscreen(m_window, false);
        success = SDL_SetWindowBordered(m_window, request.mode == WindowMode::Windowed) && success;
        success = SDL_SetWindowPosition(m_window, request.position.x, request.position.y) && success;
        success = SDL_SetWindowSize(
            m_window,
            static_cast<int>(request.logical_size.width),
            static_cast<int>(request.logical_size.height)) && success;

        if (!success)
            Msg("! SDL window-state request failed: %s", SDL_GetError());

        detail::RawPlatformEvent observed_event = {};
        observed_event.type = PlatformEventType::WindowChanged;
        observed_event.changed_fields = detail::WindowObservationField::Mode;
        observed_event.observed.mode = observed_mode();
        m_pending_events.push_back(observed_event);
        return success;
    }

    bool poll_event(detail::RawPlatformEvent& event) override
    {
        if (!m_pending_events.empty())
        {
            event = m_pending_events.front();
            m_pending_events.pop_front();
            return true;
        }

        SDL_Event sdl_event = {};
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
                event.changed_fields = detail::WindowObservationField::Focused;
                event.observed.focused = true;
                return true;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                event.type = PlatformEventType::FocusLost;
                event.changed_fields = detail::WindowObservationField::Focused;
                event.observed.focused = false;
                return true;
            case SDL_EVENT_WINDOW_MINIMIZED:
                event.type = PlatformEventType::Minimized;
                event.changed_fields = detail::WindowObservationField::Minimized;
                event.observed.minimized = true;
                return true;
            case SDL_EVENT_WINDOW_RESTORED:
                event.type = PlatformEventType::Restored;
                event.changed_fields = detail::WindowObservationField::Minimized;
                event.observed.minimized = false;
                return true;
            case SDL_EVENT_WINDOW_MOVED:
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::Position |
                    detail::WindowObservationField::Mode;
                event.observed.position = { sdl_event.window.data1, sdl_event.window.data2 };
                event.observed.mode = observed_mode();
                return true;
            case SDL_EVENT_WINDOW_RESIZED:
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::LogicalSize |
                    detail::WindowObservationField::Mode;
                event.observed.logical_size = {
                    static_cast<std::uint32_t>(sdl_event.window.data1),
                    static_cast<std::uint32_t>(sdl_event.window.data2),
                };
                event.observed.mode = observed_mode();
                return true;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::PixelSize |
                    detail::WindowObservationField::Mode;
                event.observed.pixel_size = {
                    static_cast<std::uint32_t>(sdl_event.window.data1),
                    static_cast<std::uint32_t>(sdl_event.window.data2),
                };
                event.observed.mode = observed_mode();
                return true;
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
                event.type = PlatformEventType::DisplayChanged;
                return true;
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                event.type = PlatformEventType::DisplayChanged;
                event.changed_fields = detail::WindowObservationField::DisplayScale;
                event.observed.display_scale = SDL_GetWindowDisplayScale(m_window);
                return true;
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::Mode;
                event.observed.mode = WindowMode::Borderless;
                return true;
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::Mode;
                event.observed.mode = observed_mode();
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

    bool set_cursor_mode(CursorMode mode) override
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

    bool set_cursor_visible(bool visible) override
    {
        return visible ? SDL_ShowCursor() : SDL_HideCursor();
    }

    void activate_window() override
    {
        if (m_window)
            SDL_RaiseWindow(m_window);
    }

    void* r4_native_window_handle() const
    {
        if (!m_window)
            return nullptr;

#ifdef _WIN32
        SDL_PropertiesID const properties = SDL_GetWindowProperties(m_window);
        return SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#else
        return nullptr;
#endif
    }

private:
    WindowMode observed_mode() const
    {
        SDL_WindowFlags const flags = SDL_GetWindowFlags(m_window);
        return (flags & (SDL_WINDOW_BORDERLESS | SDL_WINDOW_FULLSCREEN)) != 0 ?
            WindowMode::Borderless : WindowMode::Windowed;
    }

    bool query_window_state(WindowObservedState& observed) const
    {
        int x = 0;
        int y = 0;
        int logical_width = 0;
        int logical_height = 0;
        int pixel_width = 0;
        int pixel_height = 0;
        if (!SDL_GetWindowPosition(m_window, &x, &y) ||
            !SDL_GetWindowSize(m_window, &logical_width, &logical_height) ||
            !SDL_GetWindowSizeInPixels(m_window, &pixel_width, &pixel_height))
        {
            return false;
        }

        float const display_scale = SDL_GetWindowDisplayScale(m_window);
        if (display_scale <= 0.0f || logical_width < 0 || logical_height < 0 ||
            pixel_width < 0 || pixel_height < 0)
        {
            return false;
        }

        SDL_WindowFlags const flags = SDL_GetWindowFlags(m_window);
        observed = {
            observed_mode(),
            { x, y },
            { static_cast<std::uint32_t>(logical_width), static_cast<std::uint32_t>(logical_height) },
            { static_cast<std::uint32_t>(pixel_width), static_cast<std::uint32_t>(pixel_height) },
            display_scale,
            (flags & SDL_WINDOW_INPUT_FOCUS) != 0,
            (flags & SDL_WINDOW_MINIMIZED) != 0,
        };
        return true;
    }

private:
    SDL_Window* m_window = nullptr;
    std::deque<detail::RawPlatformEvent> m_pending_events;
};
} // namespace

std::unique_ptr<PlatformRuntime> create_sdl_platform_runtime()
{
    return detail::make_platform_runtime(std::make_unique<SdlPlatformRuntimeBackend>());
}

void* r4_native_window_handle(PlatformRuntime& runtime)
{
    auto* backend = dynamic_cast<SdlPlatformRuntimeBackend*>(&detail::PlatformRuntimeAccess::backend(runtime));
    return backend ? backend->r4_native_window_handle() : nullptr;
}
} // namespace platform
} // namespace xray
