#include "xrEngine/Platform/SdlMouseTranslation.h"
#include "xrEngine/Platform/SdlCursorPolicy.h"

#include <SDL3/SDL_events.h>

#include <cstdlib>
#include <iostream>

namespace
{
using xray::input::InputEventType;
using xray::platform::detail::convert_sdl_mouse_button_event;
using xray::platform::detail::convert_sdl_mouse_motion_event;
using xray::platform::detail::convert_sdl_mouse_wheel_event;
using xray::platform::detail::sdl_window_coordinate;
using xray::platform::detail::SdlCursorPolicy;
using xray::platform::detail::SdlEffectiveCursorPolicy;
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

    for (unsigned button = 0; button <= 255; ++button)
    {
        bool const supported = button >= 1 && button <= 8;
        if (translate_sdl_mouse_button(static_cast<std::uint8_t>(button)).has_value() != supported)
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

void motion_converter_scales_absolute_axes_independently_and_preserves_raw_relative_deltas()
{
    SDL_MouseMotionEvent source = {};
    source.type = SDL_EVENT_MOUSE_MOTION;
    source.xrel = -3.75f;
    source.yrel = 4.875f;
    source.x = 123.25f;
    source.y = -87.5f;

    auto const converted = convert_sdl_mouse_motion_event(source, 640, 360, 960, 720);
    if (converted.type != InputEventType::MouseMotion ||
        converted.mouse_relative_x != -3.75f || converted.mouse_relative_y != 4.875f ||
        converted.mouse_absolute_x != 184.875f || converted.mouse_absolute_y != -175.0f)
    {
        fail("SDL motion converter changed raw deltas or ignored nonuniform logical-to-pixel scaling");
    }
}

void cursor_warp_coordinates_reverse_each_nonuniform_dpi_axis_independently()
{
    if (sdl_window_coordinate(321.0f, 640, 960) != 214.0f ||
        sdl_window_coordinate(-45.0f, 360, 720) != -22.5f)
    {
        fail("SDL cursor warp policy did not reverse nonuniform engine-to-window scaling");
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
        wheel_event(7.5f, 0.25f, SDL_MOUSEWHEEL_NORMAL));
    auto const normal_negative = convert_sdl_mouse_wheel_event(
        wheel_event(0.0f, -0.75f, SDL_MOUSEWHEEL_NORMAL));
    auto const flipped = convert_sdl_mouse_wheel_event(
        wheel_event(-4.25f, 0.5f, SDL_MOUSEWHEEL_FLIPPED));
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

bool equals(SdlEffectiveCursorPolicy const& actual, SdlEffectiveCursorPolicy const& expected)
{
    return actual.relative == expected.relative && actual.grabbed == expected.grabbed &&
        actual.visible == expected.visible;
}

void cursor_policy_applies_exact_normal_confined_and_relative_modes_without_capture_state()
{
    SdlCursorPolicy policy;
    if (!equals(policy.effective(), { false, false, true }))
        fail("unfocused SDL cursor policy was not safely suspended");

    policy.initialize_focus(true);
    if (policy.requested_mode() != xray::platform::CursorMode::Normal ||
        !equals(policy.effective(), { false, false, true }))
    {
        fail("initial focused SDL cursor policy was not active normal mode");
    }

    policy.request_visibility(false);
    if (!equals(policy.effective(), { false, false, false }))
        fail("normal cursor mode did not apply requested visibility");

    policy.request_mode(xray::platform::CursorMode::ConfinedToWindow);
    if (policy.requested_mode() != xray::platform::CursorMode::ConfinedToWindow ||
        !equals(policy.effective(), { false, true, false }))
    {
        fail("confined cursor mode did not apply grab and visibility exactly");
    }

    policy.request_visibility(true);
    policy.request_mode(xray::platform::CursorMode::Relative);
    if (policy.requested_mode() != xray::platform::CursorMode::Relative ||
        !equals(policy.effective(), { true, true, false }))
    {
        fail("relative cursor mode did not apply relative, grab, and hidden state exactly");
    }
}

void focus_loss_suspends_relative_mode_until_explicit_reactivation_without_losing_request()
{
    SdlCursorPolicy policy;
    policy.initialize_focus(true);
    policy.request_mode(xray::platform::CursorMode::Relative);
    if (!equals(policy.effective(), { true, true, false }))
        fail("precondition cursor policy was not effective before focus loss");

    policy.focus_lost();
    if (policy.requested_mode() != xray::platform::CursorMode::Relative ||
        !equals(policy.effective(), { false, false, true }))
    {
        fail("focus loss did not immediately suspend policy while retaining requests");
    }

    policy.focus_gained();
    if (!equals(policy.effective(), { false, false, true }))
        fail("focus gain restored mouse policy before engine activation");

    policy.set_input_active(true);
    if (policy.requested_mode() != xray::platform::CursorMode::Relative ||
        !equals(policy.effective(), { true, true, false }))
        fail("engine reactivation did not restore the exact requested cursor policy");

    policy.set_input_active(false);
    if (!equals(policy.effective(), { false, false, true }))
        fail("explicit input deactivation did not suspend mouse policy");
}

void only_the_game_shows_a_pointer_while_it_has_the_focus()
{
    using xray::platform::CursorMode;
    constexpr SdlEffectiveCursorPolicy menu = { false, true, false };
    constexpr SdlEffectiveCursorPolicy play = { true, true, false };
    constexpr SdlEffectiveCursorPolicy elsewhere = { false, false, true };

    // As the engine starts: nobody has asked to hide the pointer of the system.
    SdlCursorPolicy policy;
    policy.initialize_focus(false);
    policy.request_mode(CursorMode::ConfinedToWindow);
    if (!equals(policy.effective(), elsewhere))
        fail("a window without the focus took the pointer");
    policy.focus_gained();
    policy.set_input_active(true);
    if (!equals(policy.effective(), menu))
        fail("the first menu shows two pointers");

    for (CursorMode const mode : { CursorMode::Relative, CursorMode::ConfinedToWindow, CursorMode::Relative })
    {
        SdlEffectiveCursorPolicy const& expected = mode == CursorMode::Relative ? play : menu;
        policy.request_mode(mode);
        if (!equals(policy.effective(), expected))
            fail("a change between play and menu shows a wrong pointer");
        policy.focus_lost();
        if (!equals(policy.effective(), elsewhere))
            fail("the system has no free pointer after a switch to another window");
        policy.request_visibility(true);
        policy.focus_gained();
        policy.set_input_active(true);
        if (!equals(policy.effective(), expected))
            fail("a switch back does not restore the pointer of the game");
    }

    policy.request_mode(CursorMode::Normal);
    if (!equals(policy.effective(), elsewhere))
        fail("the end of the game does not give the pointer back");
}
} // namespace

int main()
{
    all_supported_buttons_map_to_exact_legacy_receiver_indices();
    button_converter_distinguishes_down_up_invalid_button_and_event_type();
    motion_converter_scales_absolute_axes_independently_and_preserves_raw_relative_deltas();
    cursor_warp_coordinates_reverse_each_nonuniform_dpi_axis_independently();
    wheel_converter_preserves_fractional_vertical_sign_and_ignores_horizontal_only();
    cursor_policy_applies_exact_normal_confined_and_relative_modes_without_capture_state();
    focus_loss_suspends_relative_mode_until_explicit_reactivation_without_losing_request();
    only_the_game_shows_a_pointer_while_it_has_the_focus();
    return EXIT_SUCCESS;
}
