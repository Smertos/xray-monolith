#include "xrEngine/Platform/SdlKeyboardTranslation.h"

#include <SDL3/SDL_keyboard.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace
{
using xray::input::PhysicalKey;
using xray::platform::detail::convert_sdl_keyboard_event;
using xray::platform::detail::translate_sdl_scancode;

[[noreturn]] void fail(const char* message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void every_trustworthy_sdl_scancode_maps_to_its_stable_physical_key()
{
    struct Mapping
    {
        SDL_Scancode scancode;
        PhysicalKey expected;
    };

    Mapping const mappings[] = {
        { SDL_SCANCODE_ESCAPE, PhysicalKey::Escape },
        { SDL_SCANCODE_1, PhysicalKey::Digit1 },
        { SDL_SCANCODE_2, PhysicalKey::Digit2 },
        { SDL_SCANCODE_3, PhysicalKey::Digit3 },
        { SDL_SCANCODE_4, PhysicalKey::Digit4 },
        { SDL_SCANCODE_5, PhysicalKey::Digit5 },
        { SDL_SCANCODE_6, PhysicalKey::Digit6 },
        { SDL_SCANCODE_7, PhysicalKey::Digit7 },
        { SDL_SCANCODE_8, PhysicalKey::Digit8 },
        { SDL_SCANCODE_9, PhysicalKey::Digit9 },
        { SDL_SCANCODE_0, PhysicalKey::Digit0 },
        { SDL_SCANCODE_MINUS, PhysicalKey::Minus },
        { SDL_SCANCODE_EQUALS, PhysicalKey::Equals },
        { SDL_SCANCODE_BACKSPACE, PhysicalKey::Backspace },
        { SDL_SCANCODE_TAB, PhysicalKey::Tab },
        { SDL_SCANCODE_Q, PhysicalKey::Q },
        { SDL_SCANCODE_W, PhysicalKey::W },
        { SDL_SCANCODE_E, PhysicalKey::E },
        { SDL_SCANCODE_R, PhysicalKey::R },
        { SDL_SCANCODE_T, PhysicalKey::T },
        { SDL_SCANCODE_Y, PhysicalKey::Y },
        { SDL_SCANCODE_U, PhysicalKey::U },
        { SDL_SCANCODE_I, PhysicalKey::I },
        { SDL_SCANCODE_O, PhysicalKey::O },
        { SDL_SCANCODE_P, PhysicalKey::P },
        { SDL_SCANCODE_LEFTBRACKET, PhysicalKey::LeftBracket },
        { SDL_SCANCODE_RIGHTBRACKET, PhysicalKey::RightBracket },
        { SDL_SCANCODE_RETURN, PhysicalKey::Enter },
        { SDL_SCANCODE_LCTRL, PhysicalKey::LeftControl },
        { SDL_SCANCODE_A, PhysicalKey::A },
        { SDL_SCANCODE_S, PhysicalKey::S },
        { SDL_SCANCODE_D, PhysicalKey::D },
        { SDL_SCANCODE_F, PhysicalKey::F },
        { SDL_SCANCODE_G, PhysicalKey::G },
        { SDL_SCANCODE_H, PhysicalKey::H },
        { SDL_SCANCODE_J, PhysicalKey::J },
        { SDL_SCANCODE_K, PhysicalKey::K },
        { SDL_SCANCODE_L, PhysicalKey::L },
        { SDL_SCANCODE_SEMICOLON, PhysicalKey::Semicolon },
        { SDL_SCANCODE_APOSTROPHE, PhysicalKey::Apostrophe },
        { SDL_SCANCODE_GRAVE, PhysicalKey::Grave },
        { SDL_SCANCODE_LSHIFT, PhysicalKey::LeftShift },
        { SDL_SCANCODE_BACKSLASH, PhysicalKey::Backslash },
        { SDL_SCANCODE_Z, PhysicalKey::Z },
        { SDL_SCANCODE_X, PhysicalKey::X },
        { SDL_SCANCODE_C, PhysicalKey::C },
        { SDL_SCANCODE_V, PhysicalKey::V },
        { SDL_SCANCODE_B, PhysicalKey::B },
        { SDL_SCANCODE_N, PhysicalKey::N },
        { SDL_SCANCODE_M, PhysicalKey::M },
        { SDL_SCANCODE_COMMA, PhysicalKey::Comma },
        { SDL_SCANCODE_PERIOD, PhysicalKey::Period },
        { SDL_SCANCODE_SLASH, PhysicalKey::Slash },
        { SDL_SCANCODE_RSHIFT, PhysicalKey::RightShift },
        { SDL_SCANCODE_KP_MULTIPLY, PhysicalKey::KeypadMultiply },
        { SDL_SCANCODE_LALT, PhysicalKey::LeftAlt },
        { SDL_SCANCODE_SPACE, PhysicalKey::Space },
        { SDL_SCANCODE_CAPSLOCK, PhysicalKey::CapsLock },
        { SDL_SCANCODE_F1, PhysicalKey::F1 },
        { SDL_SCANCODE_F2, PhysicalKey::F2 },
        { SDL_SCANCODE_F3, PhysicalKey::F3 },
        { SDL_SCANCODE_F4, PhysicalKey::F4 },
        { SDL_SCANCODE_F5, PhysicalKey::F5 },
        { SDL_SCANCODE_F6, PhysicalKey::F6 },
        { SDL_SCANCODE_F7, PhysicalKey::F7 },
        { SDL_SCANCODE_F8, PhysicalKey::F8 },
        { SDL_SCANCODE_F9, PhysicalKey::F9 },
        { SDL_SCANCODE_F10, PhysicalKey::F10 },
        { SDL_SCANCODE_NUMLOCKCLEAR, PhysicalKey::NumLock },
        { SDL_SCANCODE_SCROLLLOCK, PhysicalKey::ScrollLock },
        { SDL_SCANCODE_KP_7, PhysicalKey::Keypad7 },
        { SDL_SCANCODE_KP_8, PhysicalKey::Keypad8 },
        { SDL_SCANCODE_KP_9, PhysicalKey::Keypad9 },
        { SDL_SCANCODE_KP_MINUS, PhysicalKey::KeypadMinus },
        { SDL_SCANCODE_KP_4, PhysicalKey::Keypad4 },
        { SDL_SCANCODE_KP_5, PhysicalKey::Keypad5 },
        { SDL_SCANCODE_KP_6, PhysicalKey::Keypad6 },
        { SDL_SCANCODE_KP_PLUS, PhysicalKey::KeypadPlus },
        { SDL_SCANCODE_KP_1, PhysicalKey::Keypad1 },
        { SDL_SCANCODE_KP_2, PhysicalKey::Keypad2 },
        { SDL_SCANCODE_KP_3, PhysicalKey::Keypad3 },
        { SDL_SCANCODE_KP_0, PhysicalKey::Keypad0 },
        { SDL_SCANCODE_KP_PERIOD, PhysicalKey::KeypadPeriod },
        { SDL_SCANCODE_NONUSBACKSLASH, PhysicalKey::NonUSBackslash },
        { SDL_SCANCODE_F11, PhysicalKey::F11 },
        { SDL_SCANCODE_F12, PhysicalKey::F12 },
        { SDL_SCANCODE_F13, PhysicalKey::F13 },
        { SDL_SCANCODE_F14, PhysicalKey::F14 },
        { SDL_SCANCODE_F15, PhysicalKey::F15 },
        { SDL_SCANCODE_KP_EQUALS, PhysicalKey::KeypadEquals },
        { SDL_SCANCODE_KP_ENTER, PhysicalKey::KeypadEnter },
        { SDL_SCANCODE_RCTRL, PhysicalKey::RightControl },
        { SDL_SCANCODE_KP_COMMA, PhysicalKey::KeypadComma },
        { SDL_SCANCODE_KP_DIVIDE, PhysicalKey::KeypadDivide },
        { SDL_SCANCODE_PRINTSCREEN, PhysicalKey::PrintScreen },
        { SDL_SCANCODE_RALT, PhysicalKey::RightAlt },
        { SDL_SCANCODE_PAUSE, PhysicalKey::Pause },
        { SDL_SCANCODE_HOME, PhysicalKey::Home },
        { SDL_SCANCODE_UP, PhysicalKey::ArrowUp },
        { SDL_SCANCODE_PAGEUP, PhysicalKey::PageUp },
        { SDL_SCANCODE_LEFT, PhysicalKey::ArrowLeft },
        { SDL_SCANCODE_RIGHT, PhysicalKey::ArrowRight },
        { SDL_SCANCODE_END, PhysicalKey::End },
        { SDL_SCANCODE_DOWN, PhysicalKey::ArrowDown },
        { SDL_SCANCODE_PAGEDOWN, PhysicalKey::PageDown },
        { SDL_SCANCODE_INSERT, PhysicalKey::Insert },
        { SDL_SCANCODE_DELETE, PhysicalKey::Delete },
        { SDL_SCANCODE_LGUI, PhysicalKey::LeftSuper },
        { SDL_SCANCODE_RGUI, PhysicalKey::RightSuper },
        { SDL_SCANCODE_APPLICATION, PhysicalKey::Application },
        { SDL_SCANCODE_INTERNATIONAL2, PhysicalKey::Kana },
        { SDL_SCANCODE_INTERNATIONAL4, PhysicalKey::Convert },
        { SDL_SCANCODE_INTERNATIONAL5, PhysicalKey::NoConvert },
        { SDL_SCANCODE_INTERNATIONAL3, PhysicalKey::Yen },
    };

    std::size_t expected_count[static_cast<std::size_t>(PhysicalKey::Count)] = {};
    for (Mapping const& mapping : mappings)
    {
        if (translate_sdl_scancode(mapping.scancode) != mapping.expected)
            fail("SDL scancode changed its explicit stable physical-key identity");
        std::size_t const index = static_cast<std::size_t>(mapping.expected);
        if (++expected_count[index] != 1)
            fail("two SDL scancodes share an undocumented physical-key identity");
    }
    if ((sizeof(mappings) / sizeof(mappings[0])) !=
        static_cast<std::size_t>(PhysicalKey::Count) - 1)
    {
        fail("SDL translation does not cover every trustworthy physical key");
    }

    std::size_t actual_count[static_cast<std::size_t>(PhysicalKey::Count)] = {};
    for (int value = SDL_SCANCODE_UNKNOWN; value < SDL_SCANCODE_COUNT; ++value)
    {
        PhysicalKey const translated = translate_sdl_scancode(static_cast<SDL_Scancode>(value));
        if (translated != PhysicalKey::Unknown)
            ++actual_count[static_cast<std::size_t>(translated)];
    }
    for (std::size_t index = 1; index < static_cast<std::size_t>(PhysicalKey::Count); ++index)
    {
        if (actual_count[index] != expected_count[index])
            fail("full SDL scancode range contains a missing, duplicate, or undocumented mapping");
    }
}

void ambiguous_and_non_keyboard_scancodes_remain_unknown()
{
    SDL_Scancode const unsupported[] = {
        SDL_SCANCODE_UNKNOWN,
        SDL_SCANCODE_NONUSHASH,
        SDL_SCANCODE_INTERNATIONAL1,
        SDL_SCANCODE_INTERNATIONAL6,
        SDL_SCANCODE_INTERNATIONAL9,
        SDL_SCANCODE_LANG1,
        SDL_SCANCODE_LANG2,
        SDL_SCANCODE_LANG3,
        SDL_SCANCODE_LANG4,
        SDL_SCANCODE_LANG5,
        SDL_SCANCODE_KP_AT,
        SDL_SCANCODE_KP_COLON,
        SDL_SCANCODE_KP_VERTICALBAR,
        SDL_SCANCODE_STOP,
        SDL_SCANCODE_EXECUTE,
        SDL_SCANCODE_CUT,
        SDL_SCANCODE_F24,
    };

    for (SDL_Scancode scancode : unsupported)
    {
        if (translate_sdl_scancode(scancode) != PhysicalKey::Unknown)
            fail("ambiguous or unsupported SDL scancode gained a guessed identity");
    }
}

void stable_names_honor_bounds_and_preserve_legacy_fallback_gaps()
{
    using xray::platform::detail::stable_sdl_key_name;
    char destination[64] = "sentinel";
    if (stable_sdl_key_name(0x1e, nullptr, sizeof(destination)) ||
        stable_sdl_key_name(0x1e, destination, 0) ||
        stable_sdl_key_name(0, destination, sizeof(destination)))
        fail("invalid stable-name destination or legacy identity succeeded");

    struct LatinKeyName
    {
        PhysicalKey key;
        char const* expected;
    };
    LatinKeyName const latin_key_names[] = {
        { PhysicalKey::A, "A" }, { PhysicalKey::B, "B" }, { PhysicalKey::C, "C" },
        { PhysicalKey::D, "D" }, { PhysicalKey::E, "E" }, { PhysicalKey::F, "F" },
        { PhysicalKey::G, "G" }, { PhysicalKey::H, "H" }, { PhysicalKey::I, "I" },
        { PhysicalKey::J, "J" }, { PhysicalKey::K, "K" }, { PhysicalKey::L, "L" },
        { PhysicalKey::M, "M" }, { PhysicalKey::N, "N" }, { PhysicalKey::O, "O" },
        { PhysicalKey::P, "P" }, { PhysicalKey::Q, "Q" }, { PhysicalKey::R, "R" },
        { PhysicalKey::S, "S" }, { PhysicalKey::T, "T" }, { PhysicalKey::U, "U" },
        { PhysicalKey::V, "V" }, { PhysicalKey::W, "W" }, { PhysicalKey::X, "X" },
        { PhysicalKey::Y, "Y" }, { PhysicalKey::Z, "Z" },
    };
    for (LatinKeyName const& expected : latin_key_names)
    {
        destination[0] = 'x';
        if (!stable_sdl_key_name(
                xray::input::legacy_key_code(expected.key), destination, sizeof(destination)) ||
            std::strcmp(destination, expected.expected) != 0)
        {
            fail("supported physical Latin key lost its stable display name");
        }
    }

    destination[0] = 'x';
    if (stable_sdl_key_name(0x1e, destination, 1) || destination[0] != '\0')
        fail("stable name overran or retained a too-small destination");

    xray::input::LegacyKeyCode const intentional_fallbacks[] = {
        0x90, // DIK_PREVTRACK collides with legacy DIK_CIRCUMFLEX
        0x91, // DIK_AT
        0x92, // DIK_COLON
        0x93, // DIK_UNDERLINE
        0x94, // DIK_KANJI
        0x95, // DIK_STOP
        0x96, // DIK_AX
        0x97, // DIK_UNLABELED collides with SDL CUT identity on Windows
    };
    for (xray::input::LegacyKeyCode code : intentional_fallbacks)
    {
        destination[0] = 'x';
        if (stable_sdl_key_name(code, destination, sizeof(destination)) || destination[0] != '\0')
            fail("ambiguous legacy name bypassed the caller's persisted fallback");
    }
}

SDL_KeyboardEvent keyboard_event(
    SDL_EventType type, SDL_Scancode scancode, SDL_Keycode keycode, bool repeated = false,
    SDL_Keymod modifiers = SDL_KMOD_NONE)
{
    SDL_KeyboardEvent event = {};
    event.type = type;
    event.scancode = scancode;
    event.key = keycode;
    event.repeat = repeated;
    event.mod = modifiers;
    return event;
}

void converter_uses_scancode_when_keycode_disagrees_in_both_directions()
{
    auto a_from_b = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A, SDLK_B));
    auto b_from_a = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_B, SDLK_A));
    if (!a_from_b || a_from_b->key != PhysicalKey::A ||
        a_from_b->type != xray::input::InputEventType::KeyPressed ||
        !b_from_a || b_from_a->key != PhysicalKey::B ||
        b_from_a->type != xray::input::InputEventType::KeyPressed)
    {
        fail("layout keycode overrode the physical SDL scancode");
    }

    auto same_symbol_a = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A, SDLK_X));
    auto same_symbol_b = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_B, SDLK_X));
    if (!same_symbol_a || !same_symbol_b || same_symbol_a->key != PhysicalKey::A ||
        same_symbol_b->key != PhysicalKey::B)
    {
        fail("two physical scancodes sharing one keycode collapsed into one binding");
    }
}

void press_and_release_identity_survives_layout_change()
{
    auto pressed = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_Q, SDLK_Q));
    auto released = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_UP, SDL_SCANCODE_Q, static_cast<SDL_Keycode>(0x0439)));
    if (!pressed || !released || pressed->key != PhysicalKey::Q || released->key != PhysicalKey::Q ||
        pressed->type != xray::input::InputEventType::KeyPressed ||
        released->type != xray::input::InputEventType::KeyReleased ||
        xray::input::legacy_key_code(pressed->key) != xray::input::legacy_key_code(released->key))
    {
        fail("layout change split one physical press/release binding identity");
    }
}

void converter_distinguishes_down_repeat_up_unknown_and_non_key_events()
{
    auto down = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A, SDLK_A));
    auto repeat = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A, SDLK_A, true));
    auto up = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_UP, SDL_SCANCODE_A, SDLK_A));
    auto unknown = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_UNKNOWN, SDLK_UNKNOWN));
    auto non_key = convert_sdl_keyboard_event(
        keyboard_event(SDL_EVENT_MOUSE_MOTION, SDL_SCANCODE_A, SDLK_A));

    if (!down || down->type != xray::input::InputEventType::KeyPressed ||
        !repeat || repeat->type != xray::input::InputEventType::KeyRepeated ||
        !up || up->type != xray::input::InputEventType::KeyReleased ||
        !unknown || unknown->key != PhysicalKey::Unknown ||
        unknown->type != xray::input::InputEventType::KeyPressed || non_key)
    {
        fail("SDL keyboard converter changed event-kind or Unknown/nullopt semantics");
    }
}

void converter_publishes_explicit_num_lock_state_for_every_keyboard_transition()
{
    auto down = convert_sdl_keyboard_event(keyboard_event(
        SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A, SDLK_KP_7, false, SDL_KMOD_NUM));
    auto repeat = convert_sdl_keyboard_event(keyboard_event(
        SDL_EVENT_KEY_DOWN, SDL_SCANCODE_B, SDLK_KP_8, true, SDL_KMOD_LSHIFT));
    auto up = convert_sdl_keyboard_event(keyboard_event(
        SDL_EVENT_KEY_UP, SDL_SCANCODE_Q, SDLK_KP_9, false,
        static_cast<SDL_Keymod>(SDL_KMOD_NUM | SDL_KMOD_RCTRL)));

    if (!down || down->type != xray::input::InputEventType::KeyPressed ||
        down->key != PhysicalKey::A || !down->has_num_lock_state || !down->num_lock_enabled)
    {
        fail("SDL keydown did not publish enabled NumLock independently of its conflicting keycode");
    }
    if (!repeat || repeat->type != xray::input::InputEventType::KeyRepeated ||
        repeat->key != PhysicalKey::B || !repeat->has_num_lock_state || repeat->num_lock_enabled)
    {
        fail("SDL repeat did not publish explicit disabled NumLock independently of other modifiers");
    }
    if (!up || up->type != xray::input::InputEventType::KeyReleased ||
        up->key != PhysicalKey::Q || !up->has_num_lock_state || !up->num_lock_enabled)
    {
        fail("SDL keyup did not publish enabled NumLock independently of its conflicting keycode");
    }
}
} // namespace

int main()
{
    every_trustworthy_sdl_scancode_maps_to_its_stable_physical_key();
    ambiguous_and_non_keyboard_scancodes_remain_unknown();
    stable_names_honor_bounds_and_preserve_legacy_fallback_gaps();
    converter_uses_scancode_when_keycode_disagrees_in_both_directions();
    press_and_release_identity_survives_layout_change();
    converter_distinguishes_down_repeat_up_unknown_and_non_key_events();
    converter_publishes_explicit_num_lock_state_for_every_keyboard_transition();
    return EXIT_SUCCESS;
}
