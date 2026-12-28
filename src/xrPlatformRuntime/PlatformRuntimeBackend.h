#pragma once

#ifndef XR_MODULES
#include "PlatformRuntime.h"
#endif

#include <cstddef>
#include <memory>
#include <vector>

namespace xray
{
namespace platform
{
namespace detail
{
enum class WindowObservationField : std::uint32_t
{
    None = 0,
    Mode = 1u << 0,
    Position = 1u << 1,
    LogicalSize = 1u << 2,
    PixelSize = 1u << 3,
    DisplayScale = 1u << 4,
    Focused = 1u << 5,
    Minimized = 1u << 6,
};

constexpr WindowObservationField operator|(WindowObservationField left, WindowObservationField right)
{
    return static_cast<WindowObservationField>(
        static_cast<std::uint32_t>(left) | static_cast<std::uint32_t>(right));
}

constexpr bool contains(WindowObservationField fields, WindowObservationField field)
{
    return (static_cast<std::uint32_t>(fields) & static_cast<std::uint32_t>(field)) != 0;
}

struct RawPlatformEvent
{
    PlatformEventType type = PlatformEventType::None;
    WindowObservationField changed_fields = WindowObservationField::None;
    WindowObservedState observed = {};
    xray::input::InputEvent input = {};
};

struct WindowRect
{
    WindowPosition position = {};
    WindowExtent size = {};
};

struct WindowBorders
{
    std::uint32_t left = 0;
    std::uint32_t top = 0;
    std::uint32_t right = 0;
    std::uint32_t bottom = 0;
};

// The client area of a window that is centred with its borders in the usable
// area, and shrunk if it does not fit.
WindowRect fit_window(WindowRect const& usable, WindowBorders const& borders, WindowExtent size);

std::vector<WindowExtent> unique_resolutions(std::vector<WindowExtent> resolutions);

struct DisplayMode
{
    WindowExtent pixel_size = {};
    float refresh_rate = 0.0f;
};

// The index of the mode with this size and the closest refresh rate, or the
// number of modes if none has the size.
std::size_t choose_display_mode(std::vector<DisplayMode> const& modes, WindowExtent pixel_size, float refresh_rate);

class PlatformRuntimeBackend
{
public:
    virtual ~PlatformRuntimeBackend() = default;

    virtual bool create_main_window(WindowCreateDesc const& desc, WindowObservedState& observed) = 0;
    virtual bool request_window(WindowRequest const& request) = 0;
    virtual bool observe_window(WindowObservedState& observed) const = 0;
    virtual std::vector<DisplayMode> display_modes() const { return {}; }
    virtual WindowExtent desktop_resolution() const { return {}; }
    virtual bool poll_event(RawPlatformEvent& event) = 0;
    virtual bool set_text_input_enabled(bool) { return true; }
    virtual bool set_cursor_mode(CursorMode mode) = 0;
    virtual bool set_cursor_visible(bool visible) = 0;
    virtual bool cursor_position(WindowPosition&) const { return false; }
    virtual bool warp_cursor(WindowPosition) { return false; }
	virtual bool set_input_active(bool) { return false; }
};

class PlatformRuntimeAccess
{
public:
    static std::unique_ptr<PlatformRuntime> make(std::unique_ptr<PlatformRuntimeBackend> backend);
    static PlatformRuntimeBackend& backend(PlatformRuntime& runtime);
};

std::unique_ptr<PlatformRuntime> make_platform_runtime(std::unique_ptr<PlatformRuntimeBackend> backend);
} // namespace detail
} // namespace platform
} // namespace xray
