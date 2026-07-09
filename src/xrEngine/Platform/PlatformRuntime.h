#pragma once

namespace xray
{
namespace platform
{
enum class CursorMode
{
    Normal,
    ConfinedToWindow,
};

enum class NativeHandleKind
{
    Win32Hwnd,
    Win32Hdc,
    Win32Hinstance,
};

struct NativeHandle
{
    NativeHandleKind kind;
    void* value;
};

struct WindowCreateDesc
{
    LPCSTR title;
    u32 width;
    u32 height;
    bool topmost;
};
} // namespace platform
} // namespace xray
