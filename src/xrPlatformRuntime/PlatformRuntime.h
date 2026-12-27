#pragma once

#include "../xrInputContract/InputEvent.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace xray
{
namespace platform
{
class PlatformRuntime;

namespace detail
{
class PlatformRuntimeBackend;
class PlatformRuntimeAccess;
}

enum class CursorMode
{
    Normal,
    ConfinedToWindow,
    Relative,
};

enum class WindowMode
{
    Windowed,
    // Covers the display in its desktop resolution.
    Borderless,
    // Switches the display to the requested resolution, or lets the compositor
    // scale to it where applications cannot switch modes (Wayland).
    Fullscreen,
};

enum class WindowGraphicsCapability
{
    None,
    Vulkan,
};

struct WindowPosition
{
    std::int32_t x = 0;
    std::int32_t y = 0;
};

constexpr bool operator==(WindowPosition const& left, WindowPosition const& right)
{
    return left.x == right.x && left.y == right.y;
}

constexpr bool operator!=(WindowPosition const& left, WindowPosition const& right)
{
    return !(left == right);
}

struct WindowExtent
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

constexpr bool operator==(WindowExtent const& left, WindowExtent const& right)
{
    return left.width == right.width && left.height == right.height;
}

constexpr bool operator!=(WindowExtent const& left, WindowExtent const& right)
{
    return !(left == right);
}

struct WindowCreateDesc
{
    const char* title = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool topmost = false;
    WindowGraphicsCapability graphics = WindowGraphicsCapability::None;
};

struct WindowRequest
{
    WindowMode mode = WindowMode::Windowed;
    // In pixels. Ignored for Borderless.
    WindowExtent pixel_size = {};
    // For Fullscreen. Zero prefers the rate of the desktop.
    float refresh_rate = 0.0f;
    // A point on the display to move to. Otherwise the window stays on its own.
    std::optional<WindowPosition> display_point = {};
};

constexpr bool operator==(WindowRequest const& left, WindowRequest const& right)
{
    return left.mode == right.mode && left.pixel_size == right.pixel_size &&
        left.refresh_rate == right.refresh_rate && left.display_point == right.display_point;
}

constexpr bool operator!=(WindowRequest const& left, WindowRequest const& right)
{
    return !(left == right);
}

struct WindowObservedState
{
    WindowMode mode = WindowMode::Windowed;
    WindowPosition position = {};
    WindowExtent logical_size = {};
    WindowExtent pixel_size = {};
    float display_scale = 1.0f;
    bool focused = false;
    bool minimized = false;
};

constexpr bool operator==(WindowObservedState const& left, WindowObservedState const& right)
{
    return left.mode == right.mode && left.position == right.position && left.logical_size == right.logical_size &&
        left.pixel_size == right.pixel_size && left.display_scale == right.display_scale &&
        left.focused == right.focused && left.minimized == right.minimized;
}

constexpr bool operator!=(WindowObservedState const& left, WindowObservedState const& right)
{
    return !(left == right);
}

struct WindowState
{
    WindowRequest requested = {};
    WindowObservedState observed = {};
};

enum class PlatformEventType
{
    None,
    QuitRequested,
    FocusGained,
    FocusLost,
    Minimized,
    Restored,
    WindowChanged,
    DisplayChanged,
    Input,
};

struct PlatformEvent
{
    PlatformEventType type = PlatformEventType::None;
    WindowState window = {};
    xray::input::InputEvent input = {};
};

class PlatformRuntime final
{
public:
    ~PlatformRuntime();

    PlatformRuntime(PlatformRuntime const&) = delete;
    PlatformRuntime& operator=(PlatformRuntime const&) = delete;

    bool create_main_window(WindowCreateDesc const& desc);
    bool request_window(WindowRequest const& request);
    WindowState const& window_state() const;
    // Resolutions in pixels of the display that the window is on, ascending and
    // without duplicates.
    std::vector<WindowExtent> display_resolutions() const;
    WindowExtent desktop_resolution() const;
    void drain_events(std::vector<PlatformEvent>& events);
    bool set_text_input_enabled(bool enabled);
	bool set_cursor_mode(CursorMode mode);
    bool set_cursor_visible(bool visible);
    // Cursor positions are engine client pixels, independently of the
    // backend's logical-window coordinate system.
    bool cursor_position(WindowPosition& position) const;
    bool warp_cursor(WindowPosition position);
	bool set_input_active(bool active);

private:
    explicit PlatformRuntime(std::unique_ptr<detail::PlatformRuntimeBackend> backend);

    std::unique_ptr<detail::PlatformRuntimeBackend> m_backend;
    WindowState m_window_state = {};

    friend class detail::PlatformRuntimeAccess;
};
} // namespace platform
} // namespace xray
