#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace xray
{
namespace input
{
// Stable, SDL-free physical USB/scancode positions. Bindings never derive
// from layout-dependent SDL_Keycode values. The enumerator order is internal;
// persisted/script-visible identities are the explicit legacy codes below.
enum class PhysicalKey
{
    Unknown,
    Escape, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9, Digit0,
    Minus, Equals, Backspace, Tab, Q, W, E, R, T, Y, U, I, O, P, LeftBracket, RightBracket,
    Enter, LeftControl, A, B, C, D, F, G, H, J, K, L, M, N, S, V, X, Z, Semicolon,
    Apostrophe, Grave, LeftShift, Backslash, Comma, Period, Slash, RightShift, KeypadMultiply,
    LeftAlt, Space, CapsLock, F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, NumLock, ScrollLock,
    Keypad7, Keypad8, Keypad9, KeypadMinus, Keypad4, Keypad5, Keypad6, KeypadPlus, Keypad1,
    Keypad2, Keypad3, Keypad0, KeypadPeriod, F11, F12, F13, F14, F15, KeypadEquals,
    KeypadEnter, RightControl, KeypadComma, KeypadDivide, PrintScreen, RightAlt, Home, ArrowUp,
    PageUp, ArrowLeft, ArrowRight, End, ArrowDown, PageDown, Insert, Delete, LeftSuper,
    RightSuper, Application, Pause, NonUSBackslash, Kana, Convert, NoConvert, Yen,
    Count,
};

using LegacyKeyCode = std::uint16_t;

inline constexpr std::array<LegacyKeyCode, static_cast<std::size_t>(PhysicalKey::Count)> kLegacyKeyCodes = {
    0x00,
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,
    0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
    0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x30, 0x2e, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
    0x32, 0x31, 0x1f, 0x2f, 0x2d, 0x2c, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x33, 0x34, 0x35,
    0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43,
    0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51,
    0x52, 0x53, 0x57, 0x58, 0x64, 0x65, 0x66, 0x8d, 0x9c, 0x9d, 0xb3, 0xb5, 0xb7, 0xb8,
    0xc7, 0xc8, 0xc9, 0xcb, 0xcd, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0xdb, 0xdc, 0xdd, 0xc5, 0x56,
    0x70, 0x79, 0x7b, 0x7d,
};

constexpr LegacyKeyCode legacy_key_code(PhysicalKey key)
{
    auto const index = static_cast<std::size_t>(key);
    return index < kLegacyKeyCodes.size() ? kLegacyKeyCodes[index] : 0;
}

enum class InputEventType
{
    KeyPressed,
    KeyReleased,
    KeyRepeated,
    TextCommitted,
    TextComposition,
    MouseButtonPressed,
    MouseButtonReleased,
    MouseMotion,
    MouseWheel,
    ReleaseAll,
    FocusLost,
    FocusGained,
};

using MouseButton = std::uint8_t;
inline constexpr MouseButton kMouseButtonCount = 8;

enum class MouseAxis : std::uint8_t
{
    X,
    Y,
};

struct InputEvent
{
    InputEventType type = InputEventType::KeyPressed;
    PhysicalKey key = PhysicalKey::Unknown;
    std::string text;
    std::int32_t selection_start_codepoints = 0;
    std::int32_t selection_length_codepoints = 0;
    bool has_num_lock_state = false;
    bool num_lock_enabled = false;
    MouseButton mouse_button = 0;
    std::int32_t mouse_relative_x = 0;
    std::int32_t mouse_relative_y = 0;
    float mouse_absolute_x = 0.0f;
    float mouse_absolute_y = 0.0f;
    float mouse_wheel_y = 0.0f;
    std::int32_t legacy_mouse_wheel_delta = 0;

    static InputEvent key_pressed(PhysicalKey value)
    {
        InputEvent event; event.type = InputEventType::KeyPressed; event.key = value; return event;
    }
    static InputEvent key_pressed(PhysicalKey value, bool num_lock)
    {
        InputEvent event = key_pressed(value);
        event.has_num_lock_state = true; event.num_lock_enabled = num_lock; return event;
    }
    static InputEvent key_released(PhysicalKey value)
    {
        InputEvent event; event.type = InputEventType::KeyReleased; event.key = value; return event;
    }
    static InputEvent key_released(PhysicalKey value, bool num_lock)
    {
        InputEvent event = key_released(value);
        event.has_num_lock_state = true; event.num_lock_enabled = num_lock; return event;
    }
    static InputEvent key_repeated(PhysicalKey value)
    {
        InputEvent event; event.type = InputEventType::KeyRepeated; event.key = value; return event;
    }
    static InputEvent key_repeated(PhysicalKey value, bool num_lock)
    {
        InputEvent event = key_repeated(value);
        event.has_num_lock_state = true; event.num_lock_enabled = num_lock; return event;
    }
    static InputEvent text_committed(std::string value)
    {
        InputEvent event; event.type = InputEventType::TextCommitted; event.text = std::move(value); return event;
    }
    static InputEvent text_composition(
        std::string value, std::int32_t start, std::int32_t length)
    {
        InputEvent event; event.type = InputEventType::TextComposition; event.text = std::move(value);
        event.selection_start_codepoints = start; event.selection_length_codepoints = length; return event;
    }
    static InputEvent mouse_button_pressed(MouseButton value)
    {
        InputEvent event; event.type = InputEventType::MouseButtonPressed; event.mouse_button = value; return event;
    }
    static InputEvent mouse_button_released(MouseButton value)
    {
        InputEvent event; event.type = InputEventType::MouseButtonReleased; event.mouse_button = value; return event;
    }
    static InputEvent mouse_motion(
        std::int32_t relative_x, std::int32_t relative_y, float absolute_x, float absolute_y)
    {
        InputEvent event; event.type = InputEventType::MouseMotion;
        event.mouse_relative_x = relative_x; event.mouse_relative_y = relative_y;
        event.mouse_absolute_x = absolute_x; event.mouse_absolute_y = absolute_y; return event;
    }
    static InputEvent mouse_wheel(float vertical)
    {
        InputEvent event; event.type = InputEventType::MouseWheel; event.mouse_wheel_y = vertical; return event;
    }
    static InputEvent focus_lost()
    {
        InputEvent event; event.type = InputEventType::FocusLost; return event;
    }
    static InputEvent release_all()
    {
        InputEvent event; event.type = InputEventType::ReleaseAll; return event;
    }
    static InputEvent focus_gained()
    {
        InputEvent event; event.type = InputEventType::FocusGained; return event;
    }
};
} // namespace input
} // namespace xray
