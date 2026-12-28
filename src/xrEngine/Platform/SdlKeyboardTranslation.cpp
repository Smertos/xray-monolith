#ifdef XR_MODULES
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>
#include <string.h>
#include "xrPrelude.h"
import std.compat;
import xr.engine.pure2;
#endif
#ifndef XR_MODULES
#include "SdlKeyboardTranslation.h"
#endif

#include <SDL3/SDL_keyboard.h>

#include <cstring>

namespace xray
{
namespace platform
{
namespace detail
{
input::PhysicalKey translate_sdl_scancode(SDL_Scancode scancode)
{
    using input::PhysicalKey;
    switch (scancode)
    {
    case SDL_SCANCODE_ESCAPE: return PhysicalKey::Escape;
    case SDL_SCANCODE_1: return PhysicalKey::Digit1;
    case SDL_SCANCODE_2: return PhysicalKey::Digit2;
    case SDL_SCANCODE_3: return PhysicalKey::Digit3;
    case SDL_SCANCODE_4: return PhysicalKey::Digit4;
    case SDL_SCANCODE_5: return PhysicalKey::Digit5;
    case SDL_SCANCODE_6: return PhysicalKey::Digit6;
    case SDL_SCANCODE_7: return PhysicalKey::Digit7;
    case SDL_SCANCODE_8: return PhysicalKey::Digit8;
    case SDL_SCANCODE_9: return PhysicalKey::Digit9;
    case SDL_SCANCODE_0: return PhysicalKey::Digit0;
    case SDL_SCANCODE_MINUS: return PhysicalKey::Minus;
    case SDL_SCANCODE_EQUALS: return PhysicalKey::Equals;
    case SDL_SCANCODE_BACKSPACE: return PhysicalKey::Backspace;
    case SDL_SCANCODE_TAB: return PhysicalKey::Tab;
    case SDL_SCANCODE_Q: return PhysicalKey::Q;
    case SDL_SCANCODE_W: return PhysicalKey::W;
    case SDL_SCANCODE_E: return PhysicalKey::E;
    case SDL_SCANCODE_R: return PhysicalKey::R;
    case SDL_SCANCODE_T: return PhysicalKey::T;
    case SDL_SCANCODE_Y: return PhysicalKey::Y;
    case SDL_SCANCODE_U: return PhysicalKey::U;
    case SDL_SCANCODE_I: return PhysicalKey::I;
    case SDL_SCANCODE_O: return PhysicalKey::O;
    case SDL_SCANCODE_P: return PhysicalKey::P;
    case SDL_SCANCODE_LEFTBRACKET: return PhysicalKey::LeftBracket;
    case SDL_SCANCODE_RIGHTBRACKET: return PhysicalKey::RightBracket;
    case SDL_SCANCODE_RETURN: return PhysicalKey::Enter;
    case SDL_SCANCODE_LCTRL: return PhysicalKey::LeftControl;
    case SDL_SCANCODE_A: return PhysicalKey::A;
    case SDL_SCANCODE_S: return PhysicalKey::S;
    case SDL_SCANCODE_D: return PhysicalKey::D;
    case SDL_SCANCODE_F: return PhysicalKey::F;
    case SDL_SCANCODE_G: return PhysicalKey::G;
    case SDL_SCANCODE_H: return PhysicalKey::H;
    case SDL_SCANCODE_J: return PhysicalKey::J;
    case SDL_SCANCODE_K: return PhysicalKey::K;
    case SDL_SCANCODE_L: return PhysicalKey::L;
    case SDL_SCANCODE_SEMICOLON: return PhysicalKey::Semicolon;
    case SDL_SCANCODE_APOSTROPHE: return PhysicalKey::Apostrophe;
    case SDL_SCANCODE_GRAVE: return PhysicalKey::Grave;
    case SDL_SCANCODE_LSHIFT: return PhysicalKey::LeftShift;
    case SDL_SCANCODE_BACKSLASH: return PhysicalKey::Backslash;
    case SDL_SCANCODE_Z: return PhysicalKey::Z;
    case SDL_SCANCODE_X: return PhysicalKey::X;
    case SDL_SCANCODE_C: return PhysicalKey::C;
    case SDL_SCANCODE_V: return PhysicalKey::V;
    case SDL_SCANCODE_B: return PhysicalKey::B;
    case SDL_SCANCODE_N: return PhysicalKey::N;
    case SDL_SCANCODE_M: return PhysicalKey::M;
    case SDL_SCANCODE_COMMA: return PhysicalKey::Comma;
    case SDL_SCANCODE_PERIOD: return PhysicalKey::Period;
    case SDL_SCANCODE_SLASH: return PhysicalKey::Slash;
    case SDL_SCANCODE_RSHIFT: return PhysicalKey::RightShift;
    case SDL_SCANCODE_KP_MULTIPLY: return PhysicalKey::KeypadMultiply;
    case SDL_SCANCODE_LALT: return PhysicalKey::LeftAlt;
    case SDL_SCANCODE_SPACE: return PhysicalKey::Space;
    case SDL_SCANCODE_CAPSLOCK: return PhysicalKey::CapsLock;
    case SDL_SCANCODE_F1: return PhysicalKey::F1;
    case SDL_SCANCODE_F2: return PhysicalKey::F2;
    case SDL_SCANCODE_F3: return PhysicalKey::F3;
    case SDL_SCANCODE_F4: return PhysicalKey::F4;
    case SDL_SCANCODE_F5: return PhysicalKey::F5;
    case SDL_SCANCODE_F6: return PhysicalKey::F6;
    case SDL_SCANCODE_F7: return PhysicalKey::F7;
    case SDL_SCANCODE_F8: return PhysicalKey::F8;
    case SDL_SCANCODE_F9: return PhysicalKey::F9;
    case SDL_SCANCODE_F10: return PhysicalKey::F10;
    case SDL_SCANCODE_NUMLOCKCLEAR: return PhysicalKey::NumLock;
    case SDL_SCANCODE_SCROLLLOCK: return PhysicalKey::ScrollLock;
    case SDL_SCANCODE_KP_7: return PhysicalKey::Keypad7;
    case SDL_SCANCODE_KP_8: return PhysicalKey::Keypad8;
    case SDL_SCANCODE_KP_9: return PhysicalKey::Keypad9;
    case SDL_SCANCODE_KP_MINUS: return PhysicalKey::KeypadMinus;
    case SDL_SCANCODE_KP_4: return PhysicalKey::Keypad4;
    case SDL_SCANCODE_KP_5: return PhysicalKey::Keypad5;
    case SDL_SCANCODE_KP_6: return PhysicalKey::Keypad6;
    case SDL_SCANCODE_KP_PLUS: return PhysicalKey::KeypadPlus;
    case SDL_SCANCODE_KP_1: return PhysicalKey::Keypad1;
    case SDL_SCANCODE_KP_2: return PhysicalKey::Keypad2;
    case SDL_SCANCODE_KP_3: return PhysicalKey::Keypad3;
    case SDL_SCANCODE_KP_0: return PhysicalKey::Keypad0;
    case SDL_SCANCODE_KP_PERIOD: return PhysicalKey::KeypadPeriod;
    case SDL_SCANCODE_NONUSBACKSLASH: return PhysicalKey::NonUSBackslash;
    case SDL_SCANCODE_F11: return PhysicalKey::F11;
    case SDL_SCANCODE_F12: return PhysicalKey::F12;
    case SDL_SCANCODE_F13: return PhysicalKey::F13;
    case SDL_SCANCODE_F14: return PhysicalKey::F14;
    case SDL_SCANCODE_F15: return PhysicalKey::F15;
    case SDL_SCANCODE_KP_EQUALS: return PhysicalKey::KeypadEquals;
    case SDL_SCANCODE_KP_ENTER: return PhysicalKey::KeypadEnter;
    case SDL_SCANCODE_RCTRL: return PhysicalKey::RightControl;
    case SDL_SCANCODE_KP_COMMA: return PhysicalKey::KeypadComma;
    case SDL_SCANCODE_KP_DIVIDE: return PhysicalKey::KeypadDivide;
    case SDL_SCANCODE_PRINTSCREEN: return PhysicalKey::PrintScreen;
    case SDL_SCANCODE_RALT: return PhysicalKey::RightAlt;
    case SDL_SCANCODE_PAUSE: return PhysicalKey::Pause;
    case SDL_SCANCODE_HOME: return PhysicalKey::Home;
    case SDL_SCANCODE_UP: return PhysicalKey::ArrowUp;
    case SDL_SCANCODE_PAGEUP: return PhysicalKey::PageUp;
    case SDL_SCANCODE_LEFT: return PhysicalKey::ArrowLeft;
    case SDL_SCANCODE_RIGHT: return PhysicalKey::ArrowRight;
    case SDL_SCANCODE_END: return PhysicalKey::End;
    case SDL_SCANCODE_DOWN: return PhysicalKey::ArrowDown;
    case SDL_SCANCODE_PAGEDOWN: return PhysicalKey::PageDown;
    case SDL_SCANCODE_INSERT: return PhysicalKey::Insert;
    case SDL_SCANCODE_DELETE: return PhysicalKey::Delete;
    case SDL_SCANCODE_LGUI: return PhysicalKey::LeftSuper;
    case SDL_SCANCODE_RGUI: return PhysicalKey::RightSuper;
    case SDL_SCANCODE_APPLICATION: return PhysicalKey::Application;
    // Exact Windows SDL scancode-table inversions of the legacy DIK values.
    // Other international/LANG keys intentionally remain Unknown: their SDL
    // identities do not exactly match the persisted DirectInput identities.
    case SDL_SCANCODE_INTERNATIONAL2: return PhysicalKey::Kana;
    case SDL_SCANCODE_INTERNATIONAL4: return PhysicalKey::Convert;
    case SDL_SCANCODE_INTERNATIONAL5: return PhysicalKey::NoConvert;
    case SDL_SCANCODE_INTERNATIONAL3: return PhysicalKey::Yen;
    default: return PhysicalKey::Unknown;
    }
}

std::optional<input::InputEvent> convert_sdl_keyboard_event(SDL_KeyboardEvent const& event)
{
    // `key` is intentionally never consulted. Persisted bindings describe
    // physical positions, while SDL_Keycode is layout-dependent text meaning.
    input::PhysicalKey const key = translate_sdl_scancode(event.scancode);
    bool const num_lock_enabled = (event.mod & SDL_KMOD_NUM) != 0;
    switch (event.type)
    {
    case SDL_EVENT_KEY_DOWN:
        return event.repeat ? input::InputEvent::key_repeated(key, num_lock_enabled) :
                              input::InputEvent::key_pressed(key, num_lock_enabled);
    case SDL_EVENT_KEY_UP:
        return input::InputEvent::key_released(key, num_lock_enabled);
    default:
        return std::nullopt;
    }
}

bool stable_sdl_key_name(input::LegacyKeyCode legacy_code, char* destination, std::size_t destination_size)
{
    if (!destination || destination_size == 0 || legacy_code == 0)
        return false;

    destination[0] = '\0';
    for (int value = SDL_SCANCODE_UNKNOWN + 1; value < SDL_SCANCODE_COUNT; ++value)
    {
        SDL_Scancode const scancode = static_cast<SDL_Scancode>(value);
        input::PhysicalKey const key = translate_sdl_scancode(scancode);
        if (key == input::PhysicalKey::Unknown || input::legacy_key_code(key) != legacy_code)
            continue;

        char const* name = SDL_GetScancodeName(scancode);
        if (!name || !name[0])
            return false;
        std::size_t const length = std::strlen(name);
        if (length >= destination_size)
            return false;
        std::memcpy(destination, name, length + 1);
        return true;
    }

    // Persisted names remain the caller's fallback for intentionally unmapped
    // AT/COLON/UNDERLINE/KANJI/STOP/AX/UNLABELED and collision identities.
    return false;
}
} // namespace detail
} // namespace platform
} // namespace xray
