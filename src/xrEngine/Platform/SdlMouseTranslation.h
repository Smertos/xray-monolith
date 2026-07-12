#pragma once

#include "../../xrInputContract/InputEvent.h"

#include <SDL3/SDL_events.h>

#include <cstdint>
#include <limits>
#include <optional>

namespace xray
{
namespace platform
{
namespace detail
{
inline std::int32_t mouse_coordinate(float value)
{
    constexpr float minimum = static_cast<float>(std::numeric_limits<std::int32_t>::min());
    constexpr float maximum = static_cast<float>(std::numeric_limits<std::int32_t>::max());
    if (value <= minimum)
        return std::numeric_limits<std::int32_t>::min();
    if (value >= maximum)
        return std::numeric_limits<std::int32_t>::max();
    return static_cast<std::int32_t>(value);
}

inline float engine_client_coordinate(float logical_coordinate, int logical_extent, int pixel_extent)
{
    if (logical_extent <= 0 || pixel_extent <= 0)
        return logical_coordinate;
    return logical_coordinate * static_cast<float>(pixel_extent) / static_cast<float>(logical_extent);
}

inline float sdl_window_coordinate(float engine_coordinate, int logical_extent, int pixel_extent)
{
    if (logical_extent <= 0 || pixel_extent <= 0)
        return engine_coordinate;
    return engine_coordinate * static_cast<float>(logical_extent) / static_cast<float>(pixel_extent);
}

inline std::optional<input::MouseButton> translate_sdl_mouse_button(std::uint8_t button)
{
    switch (button)
    {
    case SDL_BUTTON_LEFT: return 0;
    case SDL_BUTTON_RIGHT: return 1;
    case SDL_BUTTON_MIDDLE: return 2;
    case SDL_BUTTON_X1: return 3;
    case SDL_BUTTON_X2: return 4;
    case 6: return 5;
    case 7: return 6;
    case 8: return 7;
    default: return std::nullopt;
    }
}

inline std::optional<input::InputEvent> convert_sdl_mouse_button_event(SDL_MouseButtonEvent const& event)
{
    auto const button = translate_sdl_mouse_button(event.button);
    if (!button)
        return std::nullopt;
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
        return input::InputEvent::mouse_button_pressed(*button);
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP)
        return input::InputEvent::mouse_button_released(*button);
    return std::nullopt;
}

inline input::InputEvent convert_sdl_mouse_motion_event(
    SDL_MouseMotionEvent const& event, int logical_width, int logical_height, int pixel_width, int pixel_height)
{
    return input::InputEvent::mouse_motion(
        mouse_coordinate(event.xrel), mouse_coordinate(event.yrel),
        engine_client_coordinate(event.x, logical_width, pixel_width),
        engine_client_coordinate(event.y, logical_height, pixel_height));
}

inline std::optional<input::InputEvent> convert_sdl_mouse_wheel_event(SDL_MouseWheelEvent const& event)
{
    // Horizontal wheel input is intentionally absent from the legacy receiver contract.
    if (event.y == 0.0f)
        return std::nullopt;
    float const vertical = event.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.y : event.y;
    return input::InputEvent::mouse_wheel(vertical);
}
} // namespace detail
} // namespace platform
} // namespace xray
