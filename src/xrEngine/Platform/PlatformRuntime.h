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

enum class WindowMode
{
    Windowed,
    Borderless,
};

struct NativeWindowHandle
{
    void* value = nullptr;
};

struct WindowCreateDesc
{
    const char* title;
    u32 width;
    u32 height;
    bool topmost;
};

enum class PlatformEventType
{
    QuitRequested,
    FocusGained,
    FocusLost,
    Minimized,
    Restored,
    WindowChanged,
    DisplayChanged,
    TextInput,
};

struct PlatformEvent
{
    PlatformEventType type;
    char text[64] = {};
};
} // namespace platform
} // namespace xray
