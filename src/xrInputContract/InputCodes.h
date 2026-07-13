#pragma once

// Stable engine input identities. These values are persisted in user configs,
// exposed to scripts, and consumed by legacy receiver callbacks. They describe
// physical keyboard positions; translated text belongs to the text-input path.
//
// Canonical names live in the project namespace and cannot collide with SDK
// macros. Guarded global aliases preserve the transitional DIK_*, DIMOFS_*,
// and MOUSE_* source contract regardless of header include order.

namespace xray
{
namespace input
{
namespace code
{
inline constexpr int Key_ESCAPE = 0x01;
inline constexpr int Key_1 = 0x02;
inline constexpr int Key_2 = 0x03;
inline constexpr int Key_3 = 0x04;
inline constexpr int Key_4 = 0x05;
inline constexpr int Key_5 = 0x06;
inline constexpr int Key_6 = 0x07;
inline constexpr int Key_7 = 0x08;
inline constexpr int Key_8 = 0x09;
inline constexpr int Key_9 = 0x0a;
inline constexpr int Key_0 = 0x0b;
inline constexpr int Key_MINUS = 0x0c;
inline constexpr int Key_EQUALS = 0x0d;
inline constexpr int Key_BACK = 0x0e;
inline constexpr int Key_TAB = 0x0f;
inline constexpr int Key_Q = 0x10;
inline constexpr int Key_W = 0x11;
inline constexpr int Key_E = 0x12;
inline constexpr int Key_R = 0x13;
inline constexpr int Key_T = 0x14;
inline constexpr int Key_Y = 0x15;
inline constexpr int Key_U = 0x16;
inline constexpr int Key_I = 0x17;
inline constexpr int Key_O = 0x18;
inline constexpr int Key_P = 0x19;
inline constexpr int Key_LBRACKET = 0x1a;
inline constexpr int Key_RBRACKET = 0x1b;
inline constexpr int Key_RETURN = 0x1c;
inline constexpr int Key_LCONTROL = 0x1d;
inline constexpr int Key_A = 0x1e;
inline constexpr int Key_S = 0x1f;
inline constexpr int Key_D = 0x20;
inline constexpr int Key_F = 0x21;
inline constexpr int Key_G = 0x22;
inline constexpr int Key_H = 0x23;
inline constexpr int Key_J = 0x24;
inline constexpr int Key_K = 0x25;
inline constexpr int Key_L = 0x26;
inline constexpr int Key_SEMICOLON = 0x27;
inline constexpr int Key_APOSTROPHE = 0x28;
inline constexpr int Key_GRAVE = 0x29;
inline constexpr int Key_LSHIFT = 0x2a;
inline constexpr int Key_BACKSLASH = 0x2b;
inline constexpr int Key_Z = 0x2c;
inline constexpr int Key_X = 0x2d;
inline constexpr int Key_C = 0x2e;
inline constexpr int Key_V = 0x2f;
inline constexpr int Key_B = 0x30;
inline constexpr int Key_N = 0x31;
inline constexpr int Key_M = 0x32;
inline constexpr int Key_COMMA = 0x33;
inline constexpr int Key_PERIOD = 0x34;
inline constexpr int Key_SLASH = 0x35;
inline constexpr int Key_RSHIFT = 0x36;
inline constexpr int Key_MULTIPLY = 0x37;
inline constexpr int Key_LMENU = 0x38;
inline constexpr int Key_SPACE = 0x39;
inline constexpr int Key_CAPITAL = 0x3a;
inline constexpr int Key_F1 = 0x3b;
inline constexpr int Key_F2 = 0x3c;
inline constexpr int Key_F3 = 0x3d;
inline constexpr int Key_F4 = 0x3e;
inline constexpr int Key_F5 = 0x3f;
inline constexpr int Key_F6 = 0x40;
inline constexpr int Key_F7 = 0x41;
inline constexpr int Key_F8 = 0x42;
inline constexpr int Key_F9 = 0x43;
inline constexpr int Key_F10 = 0x44;
inline constexpr int Key_NUMLOCK = 0x45;
inline constexpr int Key_SCROLL = 0x46;
inline constexpr int Key_NUMPAD7 = 0x47;
inline constexpr int Key_NUMPAD8 = 0x48;
inline constexpr int Key_NUMPAD9 = 0x49;
inline constexpr int Key_SUBTRACT = 0x4a;
inline constexpr int Key_NUMPAD4 = 0x4b;
inline constexpr int Key_NUMPAD5 = 0x4c;
inline constexpr int Key_NUMPAD6 = 0x4d;
inline constexpr int Key_ADD = 0x4e;
inline constexpr int Key_NUMPAD1 = 0x4f;
inline constexpr int Key_NUMPAD2 = 0x50;
inline constexpr int Key_NUMPAD3 = 0x51;
inline constexpr int Key_NUMPAD0 = 0x52;
inline constexpr int Key_DECIMAL = 0x53;
inline constexpr int Key_OEM_102 = 0x56;
inline constexpr int Key_F11 = 0x57;
inline constexpr int Key_F12 = 0x58;
inline constexpr int Key_F13 = 0x64;
inline constexpr int Key_F14 = 0x65;
inline constexpr int Key_F15 = 0x66;
inline constexpr int Key_KANA = 0x70;
inline constexpr int Key_CONVERT = 0x79;
inline constexpr int Key_NOCONVERT = 0x7b;
inline constexpr int Key_YEN = 0x7d;
inline constexpr int Key_NUMPADEQUALS = 0x8d;
inline constexpr int Key_CIRCUMFLEX = 0x90;
inline constexpr int Key_AT = 0x91;
inline constexpr int Key_COLON = 0x92;
inline constexpr int Key_UNDERLINE = 0x93;
inline constexpr int Key_KANJI = 0x94;
inline constexpr int Key_STOP = 0x95;
inline constexpr int Key_AX = 0x96;
inline constexpr int Key_UNLABELED = 0x97;
inline constexpr int Key_NUMPADENTER = 0x9c;
inline constexpr int Key_RCONTROL = 0x9d;
inline constexpr int Key_NUMPADCOMMA = 0xb3;
inline constexpr int Key_DIVIDE = 0xb5;
inline constexpr int Key_SYSRQ = 0xb7;
inline constexpr int Key_RMENU = 0xb8;
inline constexpr int Key_PAUSE = 0xc5;
inline constexpr int Key_HOME = 0xc7;
inline constexpr int Key_UP = 0xc8;
inline constexpr int Key_PRIOR = 0xc9;
inline constexpr int Key_LEFT = 0xcb;
inline constexpr int Key_RIGHT = 0xcd;
inline constexpr int Key_END = 0xcf;
inline constexpr int Key_DOWN = 0xd0;
inline constexpr int Key_NEXT = 0xd1;
inline constexpr int Key_INSERT = 0xd2;
inline constexpr int Key_DELETE = 0xd3;
inline constexpr int Key_LWIN = 0xdb;
inline constexpr int Key_RWIN = 0xdc;
inline constexpr int Key_APPS = 0xdd;

inline constexpr int MouseAxisX = 0;
inline constexpr int MouseAxisY = 4;
inline constexpr int MouseAxisZ = 8;

inline constexpr int MouseButton1 = 0x151;
inline constexpr int MouseButton2 = 0x152;
inline constexpr int MouseButton3 = 0x153;
inline constexpr int MouseButton4 = 0x154;
inline constexpr int MouseButton5 = 0x155;
inline constexpr int MouseButton6 = 0x156;
inline constexpr int MouseButton7 = 0x157;
inline constexpr int MouseButton8 = 0x158;
} // namespace code
} // namespace input
} // namespace xray

// DirectInput defines its DIK_* family as one block. If it arrived first, use
// those numerically identical macros; otherwise expose project-owned aliases.
#ifndef DIK_ESCAPE
inline constexpr int DIK_ESCAPE = xray::input::code::Key_ESCAPE;
inline constexpr int DIK_1 = xray::input::code::Key_1;
inline constexpr int DIK_2 = xray::input::code::Key_2;
inline constexpr int DIK_3 = xray::input::code::Key_3;
inline constexpr int DIK_4 = xray::input::code::Key_4;
inline constexpr int DIK_5 = xray::input::code::Key_5;
inline constexpr int DIK_6 = xray::input::code::Key_6;
inline constexpr int DIK_7 = xray::input::code::Key_7;
inline constexpr int DIK_8 = xray::input::code::Key_8;
inline constexpr int DIK_9 = xray::input::code::Key_9;
inline constexpr int DIK_0 = xray::input::code::Key_0;
inline constexpr int DIK_MINUS = xray::input::code::Key_MINUS;
inline constexpr int DIK_EQUALS = xray::input::code::Key_EQUALS;
inline constexpr int DIK_BACK = xray::input::code::Key_BACK;
inline constexpr int DIK_TAB = xray::input::code::Key_TAB;
inline constexpr int DIK_Q = xray::input::code::Key_Q;
inline constexpr int DIK_W = xray::input::code::Key_W;
inline constexpr int DIK_E = xray::input::code::Key_E;
inline constexpr int DIK_R = xray::input::code::Key_R;
inline constexpr int DIK_T = xray::input::code::Key_T;
inline constexpr int DIK_Y = xray::input::code::Key_Y;
inline constexpr int DIK_U = xray::input::code::Key_U;
inline constexpr int DIK_I = xray::input::code::Key_I;
inline constexpr int DIK_O = xray::input::code::Key_O;
inline constexpr int DIK_P = xray::input::code::Key_P;
inline constexpr int DIK_LBRACKET = xray::input::code::Key_LBRACKET;
inline constexpr int DIK_RBRACKET = xray::input::code::Key_RBRACKET;
inline constexpr int DIK_RETURN = xray::input::code::Key_RETURN;
inline constexpr int DIK_LCONTROL = xray::input::code::Key_LCONTROL;
inline constexpr int DIK_A = xray::input::code::Key_A;
inline constexpr int DIK_S = xray::input::code::Key_S;
inline constexpr int DIK_D = xray::input::code::Key_D;
inline constexpr int DIK_F = xray::input::code::Key_F;
inline constexpr int DIK_G = xray::input::code::Key_G;
inline constexpr int DIK_H = xray::input::code::Key_H;
inline constexpr int DIK_J = xray::input::code::Key_J;
inline constexpr int DIK_K = xray::input::code::Key_K;
inline constexpr int DIK_L = xray::input::code::Key_L;
inline constexpr int DIK_SEMICOLON = xray::input::code::Key_SEMICOLON;
inline constexpr int DIK_APOSTROPHE = xray::input::code::Key_APOSTROPHE;
inline constexpr int DIK_GRAVE = xray::input::code::Key_GRAVE;
inline constexpr int DIK_LSHIFT = xray::input::code::Key_LSHIFT;
inline constexpr int DIK_BACKSLASH = xray::input::code::Key_BACKSLASH;
inline constexpr int DIK_Z = xray::input::code::Key_Z;
inline constexpr int DIK_X = xray::input::code::Key_X;
inline constexpr int DIK_C = xray::input::code::Key_C;
inline constexpr int DIK_V = xray::input::code::Key_V;
inline constexpr int DIK_B = xray::input::code::Key_B;
inline constexpr int DIK_N = xray::input::code::Key_N;
inline constexpr int DIK_M = xray::input::code::Key_M;
inline constexpr int DIK_COMMA = xray::input::code::Key_COMMA;
inline constexpr int DIK_PERIOD = xray::input::code::Key_PERIOD;
inline constexpr int DIK_SLASH = xray::input::code::Key_SLASH;
inline constexpr int DIK_RSHIFT = xray::input::code::Key_RSHIFT;
inline constexpr int DIK_MULTIPLY = xray::input::code::Key_MULTIPLY;
inline constexpr int DIK_LMENU = xray::input::code::Key_LMENU;
inline constexpr int DIK_SPACE = xray::input::code::Key_SPACE;
inline constexpr int DIK_CAPITAL = xray::input::code::Key_CAPITAL;
inline constexpr int DIK_F1 = xray::input::code::Key_F1;
inline constexpr int DIK_F2 = xray::input::code::Key_F2;
inline constexpr int DIK_F3 = xray::input::code::Key_F3;
inline constexpr int DIK_F4 = xray::input::code::Key_F4;
inline constexpr int DIK_F5 = xray::input::code::Key_F5;
inline constexpr int DIK_F6 = xray::input::code::Key_F6;
inline constexpr int DIK_F7 = xray::input::code::Key_F7;
inline constexpr int DIK_F8 = xray::input::code::Key_F8;
inline constexpr int DIK_F9 = xray::input::code::Key_F9;
inline constexpr int DIK_F10 = xray::input::code::Key_F10;
inline constexpr int DIK_NUMLOCK = xray::input::code::Key_NUMLOCK;
inline constexpr int DIK_SCROLL = xray::input::code::Key_SCROLL;
inline constexpr int DIK_NUMPAD7 = xray::input::code::Key_NUMPAD7;
inline constexpr int DIK_NUMPAD8 = xray::input::code::Key_NUMPAD8;
inline constexpr int DIK_NUMPAD9 = xray::input::code::Key_NUMPAD9;
inline constexpr int DIK_SUBTRACT = xray::input::code::Key_SUBTRACT;
inline constexpr int DIK_NUMPAD4 = xray::input::code::Key_NUMPAD4;
inline constexpr int DIK_NUMPAD5 = xray::input::code::Key_NUMPAD5;
inline constexpr int DIK_NUMPAD6 = xray::input::code::Key_NUMPAD6;
inline constexpr int DIK_ADD = xray::input::code::Key_ADD;
inline constexpr int DIK_NUMPAD1 = xray::input::code::Key_NUMPAD1;
inline constexpr int DIK_NUMPAD2 = xray::input::code::Key_NUMPAD2;
inline constexpr int DIK_NUMPAD3 = xray::input::code::Key_NUMPAD3;
inline constexpr int DIK_NUMPAD0 = xray::input::code::Key_NUMPAD0;
inline constexpr int DIK_DECIMAL = xray::input::code::Key_DECIMAL;
inline constexpr int DIK_OEM_102 = xray::input::code::Key_OEM_102;
inline constexpr int DIK_F11 = xray::input::code::Key_F11;
inline constexpr int DIK_F12 = xray::input::code::Key_F12;
inline constexpr int DIK_F13 = xray::input::code::Key_F13;
inline constexpr int DIK_F14 = xray::input::code::Key_F14;
inline constexpr int DIK_F15 = xray::input::code::Key_F15;
inline constexpr int DIK_KANA = xray::input::code::Key_KANA;
inline constexpr int DIK_CONVERT = xray::input::code::Key_CONVERT;
inline constexpr int DIK_NOCONVERT = xray::input::code::Key_NOCONVERT;
inline constexpr int DIK_YEN = xray::input::code::Key_YEN;
inline constexpr int DIK_NUMPADEQUALS = xray::input::code::Key_NUMPADEQUALS;
inline constexpr int DIK_CIRCUMFLEX = xray::input::code::Key_CIRCUMFLEX;
inline constexpr int DIK_AT = xray::input::code::Key_AT;
inline constexpr int DIK_COLON = xray::input::code::Key_COLON;
inline constexpr int DIK_UNDERLINE = xray::input::code::Key_UNDERLINE;
inline constexpr int DIK_KANJI = xray::input::code::Key_KANJI;
inline constexpr int DIK_STOP = xray::input::code::Key_STOP;
inline constexpr int DIK_AX = xray::input::code::Key_AX;
inline constexpr int DIK_UNLABELED = xray::input::code::Key_UNLABELED;
inline constexpr int DIK_NUMPADENTER = xray::input::code::Key_NUMPADENTER;
inline constexpr int DIK_RCONTROL = xray::input::code::Key_RCONTROL;
inline constexpr int DIK_NUMPADCOMMA = xray::input::code::Key_NUMPADCOMMA;
inline constexpr int DIK_DIVIDE = xray::input::code::Key_DIVIDE;
inline constexpr int DIK_SYSRQ = xray::input::code::Key_SYSRQ;
inline constexpr int DIK_RMENU = xray::input::code::Key_RMENU;
inline constexpr int DIK_PAUSE = xray::input::code::Key_PAUSE;
inline constexpr int DIK_HOME = xray::input::code::Key_HOME;
inline constexpr int DIK_UP = xray::input::code::Key_UP;
inline constexpr int DIK_PRIOR = xray::input::code::Key_PRIOR;
inline constexpr int DIK_LEFT = xray::input::code::Key_LEFT;
inline constexpr int DIK_RIGHT = xray::input::code::Key_RIGHT;
inline constexpr int DIK_END = xray::input::code::Key_END;
inline constexpr int DIK_DOWN = xray::input::code::Key_DOWN;
inline constexpr int DIK_NEXT = xray::input::code::Key_NEXT;
inline constexpr int DIK_INSERT = xray::input::code::Key_INSERT;
inline constexpr int DIK_DELETE = xray::input::code::Key_DELETE;
inline constexpr int DIK_LWIN = xray::input::code::Key_LWIN;
inline constexpr int DIK_RWIN = xray::input::code::Key_RWIN;
inline constexpr int DIK_APPS = xray::input::code::Key_APPS;
inline constexpr int DIK_BACKSPACE = xray::input::code::Key_BACK;
inline constexpr int DIK_NUMPADSTAR = xray::input::code::Key_MULTIPLY;
inline constexpr int DIK_LALT = xray::input::code::Key_LMENU;
inline constexpr int DIK_CAPSLOCK = xray::input::code::Key_CAPITAL;
inline constexpr int DIK_NUMPADMINUS = xray::input::code::Key_SUBTRACT;
inline constexpr int DIK_NUMPADPLUS = xray::input::code::Key_ADD;
inline constexpr int DIK_NUMPADPERIOD = xray::input::code::Key_DECIMAL;
inline constexpr int DIK_NUMPADSLASH = xray::input::code::Key_DIVIDE;
inline constexpr int DIK_RALT = xray::input::code::Key_RMENU;
inline constexpr int DIK_UPARROW = xray::input::code::Key_UP;
inline constexpr int DIK_PGUP = xray::input::code::Key_PRIOR;
inline constexpr int DIK_LEFTARROW = xray::input::code::Key_LEFT;
inline constexpr int DIK_RIGHTARROW = xray::input::code::Key_RIGHT;
inline constexpr int DIK_DOWNARROW = xray::input::code::Key_DOWN;
inline constexpr int DIK_PGDN = xray::input::code::Key_NEXT;
#endif

// Legacy receiver identifiers keep the old DIMOUSESTATE offsets even though
// SDL supplies motion. SDK macros win when dinput.h was included first.
#ifndef DIMOFS_X
inline constexpr int DIMOFS_X = xray::input::code::MouseAxisX;
inline constexpr int DIMOFS_Y = xray::input::code::MouseAxisY;
inline constexpr int DIMOFS_Z = xray::input::code::MouseAxisZ;
#endif

#ifndef MOUSE_1
inline constexpr int MOUSE_1 = xray::input::code::MouseButton1;
inline constexpr int MOUSE_2 = xray::input::code::MouseButton2;
inline constexpr int MOUSE_3 = xray::input::code::MouseButton3;
inline constexpr int MOUSE_4 = xray::input::code::MouseButton4;
inline constexpr int MOUSE_5 = xray::input::code::MouseButton5;
inline constexpr int MOUSE_6 = xray::input::code::MouseButton6;
inline constexpr int MOUSE_7 = xray::input::code::MouseButton7;
inline constexpr int MOUSE_8 = xray::input::code::MouseButton8;
#endif

namespace xray
{
namespace input
{
inline constexpr int kLegacyKeyboardButtonCount = 256;

constexpr bool is_legacy_async_keyboard_code(int code)
{
    return code >= 0 && code < kLegacyKeyboardButtonCount;
}

constexpr int legacy_async_mouse_button_index(int legacy_code)
{
    return legacy_code >= code::MouseButton1 && legacy_code <= code::MouseButton8 ?
        legacy_code - code::MouseButton1 : -1;
}
} // namespace input
} // namespace xray

static_assert(xray::input::code::Key_ESCAPE == 0x01 &&
        xray::input::code::Key_F12 == 0x58 && xray::input::code::Key_APPS == 0xdd,
    "persisted keyboard codes must remain stable");
static_assert(xray::input::code::Key_LMENU == 0x38 && xray::input::code::Key_RMENU == 0xb8,
    "legacy keyboard alias targets must remain stable");
static_assert(xray::input::code::MouseAxisX == 0 &&
        xray::input::code::MouseAxisY == 4 && xray::input::code::MouseAxisZ == 8,
    "legacy receiver axis identifiers must remain stable");
static_assert(xray::input::code::MouseButton1 == 0x151 &&
        xray::input::code::MouseButton8 == 0x158 &&
        xray::input::code::MouseButton8 - xray::input::code::MouseButton1 == 7,
    "persisted mouse codes must remain stable and contiguous");
