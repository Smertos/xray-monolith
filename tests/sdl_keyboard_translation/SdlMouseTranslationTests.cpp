#include "xrEngine/Platform/SdlMouseTranslation.h"

#include <SDL3/SDL_events.h>

#include <cstdlib>
#include <iostream>

namespace
{
using xray::input::InputEventType;
using xray::platform::detail::convert_sdl_mouse_button_event;
using xray::platform::detail::convert_sdl_mouse_motion_event;
using xray::platform::detail::convert_sdl_mouse_wheel_event;
using xray::platform::detail::translate_sdl_mouse_button;

[[noreturn]] void fail(char const* message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void all_supported_buttons_map_to_exact_legacy_receiver_indices()
{
    struct Mapping
    {
        std::uint8_t sdl_button;
        xray::input::MouseButton receiver_index;
    };
    Mapping const mappings[] = {
        { SDL_BUTTON_LEFT, 0 },
        { SDL_BUTTON_RIGHT, 1 },
        { SDL_BUTTON_MIDDLE, 2 },
        { SDL_BUTTON_X1, 3 },
        { SDL_BUTTON_X2, 4 },
        { 6, 5 },
        { 7, 6 },
        { 8, 7 },
    };

    for (Mapping const& mapping : mappings)
    {
        auto const translated = translate_sdl_mouse_button(mapping.sdl_button);
        if (!translated || *translated != mapping.receiver_index)
            fail("SDL mouse button changed its persisted receiver index");
    }

    std::uint8_t const unsupported[] = { 0, 9, 10, 127, 255 };
    for (std::uint8_t button : unsupported)
    {
        if (translate_sdl_mouse_button(button))
            fail("out-of-range SDL mouse button gained a receiver index");
    }
}

SDL_MouseButtonEvent button_event(SDL_EventType type, std::uint8_t button)
{
    SDL_MouseButtonEvent event = {};
    event.type = type;
    event.button = button;
    return event;
}

void button_converter_distinguishes_down_up_invalid_button_and_event_type()
{
    auto const down = convert_sdl_mouse_button_event(
        button_event(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_X2));
    auto const up = convert_sdl_mouse_button_event(
        button_event(SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_X2));
    auto const invalid_button = convert_sdl_mouse_button_event(
        button_event(SDL_EVENT_MOUSE_BUTTON_DOWN, 9));
    auto const invalid_type = convert_sdl_mouse_button_event(
        button_event(SDL_EVENT_MOUSE_MOTION, SDL_BUTTON_LEFT));

    if (!down || down->type != InputEventType::MouseButtonPressed || down->mouse_button != 4 ||
        !up || up->type != InputEventType::MouseButtonReleased || up->mouse_button != 4 ||
        invalid_button || invalid_type)
    {
        fail("SDL button converter changed down/up or invalid-event semantics");
    }
}

void motion_converter_preserves_combined_relative_and_absolute_fields()
{
    SDL_MouseMotionEvent source = {};
    source.type = SDL_EVENT_MOUSE_MOTION;
    source.xrel = -3.75f;
    source.yrel = 4.875f;
    source.x = 123.25f;
    source.y = -87.5f;

    auto const converted = convert_sdl_mouse_motion_event(source);
    if (converted.type != InputEventType::MouseMotion ||
        converted.mouse_relative_x != -3 || converted.mouse_relative_y != 4 ||
        converted.mouse_absolute_x != 123.25f || converted.mouse_absolute_y != -87.5f)
    {
        fail("SDL motion converter lost relative or absolute fields");
    }
}

SDL_MouseWheelEvent wheel_event(float horizontal, float vertical, SDL_MouseWheelDirection direction)
{
    SDL_MouseWheelEvent event = {};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.x = horizontal;
    event.y = vertical;
    event.direction = direction;
    return event;
}

void wheel_converter_preserves_fractional_vertical_sign_and_ignores_horizontal_only()
{
    auto const normal = convert_sdl_mouse_wheel_event(
        wheel_event(0.0f, 0.25f, SDL_MOUSEWHEEL_NORMAL));
    auto const normal_negative = convert_sdl_mouse_wheel_event(
        wheel_event(0.0f, -0.75f, SDL_MOUSEWHEEL_NORMAL));
    auto const flipped = convert_sdl_mouse_wheel_event(
        wheel_event(0.0f, 0.5f, SDL_MOUSEWHEEL_FLIPPED));
    auto const flipped_negative = convert_sdl_mouse_wheel_event(
        wheel_event(0.0f, -0.125f, SDL_MOUSEWHEEL_FLIPPED));
    auto const horizontal_only = convert_sdl_mouse_wheel_event(
        wheel_event(3.5f, 0.0f, SDL_MOUSEWHEEL_NORMAL));

    if (!normal || normal->type != InputEventType::MouseWheel || normal->mouse_wheel_y != 0.25f ||
        !normal_negative || normal_negative->mouse_wheel_y != -0.75f ||
        !flipped || flipped->mouse_wheel_y != -0.5f ||
        !flipped_negative || flipped_negative->mouse_wheel_y != 0.125f ||
        horizontal_only)
    {
        fail("SDL wheel converter changed fractional, flipped, or horizontal-only semantics");
    }
}
} // namespace

int main()
{
    all_supported_buttons_map_to_exact_legacy_receiver_indices();
    button_converter_distinguishes_down_up_invalid_button_and_event_type();
    motion_converter_preserves_combined_relative_and_absolute_fields();
    wheel_converter_preserves_fractional_vertical_sign_and_ignores_horizontal_only();
    return EXIT_SUCCESS;
}
