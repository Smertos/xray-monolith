# SDL3 Platform Runtime Seam Research

Date: 2026-07-09

Linear: XRA-62

Purpose: identify SDL3 API shapes that should influence a future
`PlatformRuntime` module in xray-monolith. This is not an implementation plan.

## Primary SDL3 Surfaces

### Initialization

`SDL_Init(SDL_INIT_VIDEO)` initializes SDL's video subsystem and implies event
initialization. SDL documents video initialization as main-thread work. SDL
applications should pair initialization with `SDL_Quit()`, including after
partial initialization failures.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_Init>
- <https://wiki.libsdl.org/SDL3/SDL_InitFlags>
- <https://wiki.libsdl.org/SDL3/SDL_Quit>

Design implication: a platform runtime module should own platform subsystem
initialization and document that window/event operations are main-thread work.

### Window Identity

SDL3 windows are opaque `SDL_Window*` handles. `SDL_CreateWindow()` creates a
window from title, width, height, and flags. `SDL_CreateWindowWithProperties()`
supports richer creation properties, including hidden, high pixel density,
OpenGL, Vulkan, external graphics context, fullscreen, resizable, and initial
position.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_Window>
- <https://wiki.libsdl.org/SDL3/SDL_CreateWindow>
- <https://wiki.libsdl.org/SDL3/SDL_CreateWindowWithProperties>

Design implication: the engine-facing seam should expose an engine-owned
window handle, not `HWND`. Native handles should be adapter details.

### Native Window Handles

`SDL_GetWindowProperties()` exposes platform-specific read-only properties for
a window. On Windows, SDL exposes `SDL_PROP_WINDOW_WIN32_HWND_POINTER`,
`SDL_PROP_WINDOW_WIN32_HDC_POINTER`, and
`SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER`. Pointer properties are read with
`SDL_GetPointerProperty()`.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_GetWindowProperties>
- <https://wiki.libsdl.org/SDL3/SDL_PROP_WINDOW_WIN32_HWND_POINTER>
- <https://wiki.libsdl.org/SDL3/SDL_GetPointerProperty>

Design implication: native handles should be queried through an explicit
escape hatch such as `PlatformWindow::native_handle(kind)`. The normal engine
interface should not require callers to know `HWND`.

### Event Pump

SDL3 delivers input and window activity through `SDL_Event`. Typical use is to
drain events each frame with `SDL_PollEvent()`. SDL also offers event filters,
push, wait, and peep APIs.

Sources:

- <https://wiki.libsdl.org/SDL3/CategoryEvents>
- <https://wiki.libsdl.org/SDL3/SDL_Event>
- <https://wiki.libsdl.org/SDL3/SDL_PollEvent>
- <https://wiki.libsdl.org/SDL3/SDL_SetEventFilter>

Design implication: the platform runtime module should expose `poll_events()`
or `pump_events()` and translate adapter events into engine events. The engine
should not consume `SDL_Event` directly.

### Keyboard and Mouse State

SDL3 supports both event-driven input and state queries. `SDL_GetKeyboardState()`
returns state after events are processed. `SDL_GetMouseState()` returns cached
mouse state from the last event pump, and `SDL_GetRelativeMouseState()` returns
accumulated deltas since the last call.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_GetKeyboardState>
- <https://wiki.libsdl.org/SDL3/CategoryMouse>
- <https://wiki.libsdl.org/SDL3/SDL_GetMouseState>
- <https://wiki.libsdl.org/SDL3/SDL_GetRelativeMouseState>

Design implication: keep event translation and current input snapshot in the
platform runtime module. Do not model the seam as "DirectInput replacement" only.

### Mouse Capture and Cursor Confinement

SDL3 provides several mouse confinement modes:

- `SDL_SetWindowRelativeMouseMode(window, true)` hides the cursor, constrains
  it to the window while focused, and reports continuous relative motion.
- `SDL_SetWindowMouseGrab()` sets mouse grab mode.
- `SDL_SetWindowMouseRect()` confines the cursor to a rectangle in a window.
- `SDL_CaptureMouse()` tracks mouse outside a window for foreground capture
  cases, but SDL recommends relative mode or mouse grab for common game use.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_SetWindowRelativeMouseMode>
- <https://wiki.libsdl.org/SDL3/SDL_SetWindowMouseGrab>
- <https://wiki.libsdl.org/SDL3/SDL_SetWindowMouseRect>
- <https://wiki.libsdl.org/SDL3/SDL_CaptureMouse>

Design implication: the seam should expose intent-level cursor modes:
`normal`, `confined_to_window`, `relative`, and possibly `captured`. It should
not expose Win32 `ClipCursor` as the core concept.

### Display and Monitor Placement

SDL3 uses `SDL_DisplayID` and APIs such as `SDL_GetDisplays()`,
`SDL_GetDisplayBounds()`, `SDL_GetDisplayUsableBounds()`,
`SDL_GetDisplayForWindow()`, `SDL_GetDisplayForPoint()`, and
`SDL_GetDisplayForRect()`.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_GetDisplays>
- <https://wiki.libsdl.org/SDL3/SDL_GetDisplayBounds>
- <https://wiki.libsdl.org/SDL3/SDL_GetDisplayUsableBounds>
- <https://wiki.libsdl.org/SDL3/SDL_GetDisplayForWindow>
- <https://wiki.libsdl.org/SDL3/SDL_GetDisplayForPoint>
- <https://wiki.libsdl.org/SDL3/SDL_GetDisplayForRect>

Design implication: use a neutral `DisplayId` / `DisplayInfo` concept in the
engine seam, not `HMONITOR`.

### High-DPI / Pixel Size

SDL distinguishes window coordinate size from drawable pixel size. Use
`SDL_GetWindowSizeInPixels()` for client area size in pixels, and SDL emits
`SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` when pixel size changes. SDL also exposes
window pixel density and display scale.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_GetWindowSize>
- <https://wiki.libsdl.org/SDL3/SDL_GetWindowSizeInPixels>
- <https://wiki.libsdl.org/SDL3/SDL_GetWindowPixelDensity>
- <https://wiki.libsdl.org/SDL3/SDL_GetWindowDisplayScale>
- <https://wiki.libsdl.org/SDL3/README-highdpi>

Design implication: the seam should expose both logical client size and
drawable pixel size. Rendering code should depend on pixel size.

### Fullscreen

`SDL_SetWindowFullscreen()` requests fullscreen. SDL notes this can be
asynchronous on some window systems, and `SDL_SyncWindow()` can block until
changes take effect if immediate state is required. Exclusive fullscreen mode
is controlled separately with `SDL_SetWindowFullscreenMode()`.

Sources:

- <https://wiki.libsdl.org/SDL3/SDL_SetWindowFullscreen>
- <https://wiki.libsdl.org/SDL3/SDL_SetWindowFullscreenMode>

Design implication: the seam should not assume synchronous Win32-style window
state transitions. It should have requested state and observed state.

### Vulkan and OpenGL Surface Hooks

SDL3 supports Vulkan by creating an SDL window with Vulkan support, querying
required instance extensions with `SDL_Vulkan_GetInstanceExtensions()`, and
creating a `VkSurfaceKHR` with `SDL_Vulkan_CreateSurface()`.

SDL3 supports OpenGL by setting GL attributes before window/context creation,
creating an OpenGL-capable window, associating an `SDL_GLContext` with
`SDL_GL_CreateContext()`, making it current, swapping with `SDL_GL_SwapWindow()`,
and destroying it with `SDL_GL_DestroyContext()`.

Sources:

- <https://wiki.libsdl.org/SDL3/CategoryVulkan>
- <https://wiki.libsdl.org/SDL3/SDL_Vulkan_GetInstanceExtensions>
- <https://wiki.libsdl.org/SDL3/SDL_Vulkan_CreateSurface>
- <https://wiki.libsdl.org/SDL3/SDL_Vulkan_DestroySurface>
- <https://wiki.libsdl.org/SDL3/SDL_GL_SetAttribute>
- <https://wiki.libsdl.org/SDL3/SDL_GL_CreateContext>
- <https://wiki.libsdl.org/SDL3/SDL_GL_MakeCurrent>
- <https://wiki.libsdl.org/SDL3/SDL_GL_SwapWindow>
- <https://wiki.libsdl.org/SDL3/SDL_GL_DestroyContext>

Design implication: renderer integration should request platform capabilities
by intent: `native_window`, `vulkan_surface`, or `opengl_context`. Do not make
the future seam only return a platform HWND.

## Recommended Common Seam Shape

The platform runtime module should expose intent-level operations:

```cpp
struct WindowCreateDesc {
    const char* title;
    int width;
    int height;
    bool hidden;
    bool resizable;
    bool high_pixel_density;
    GraphicsSurfaceIntent graphics;
};

enum class GraphicsSurfaceIntent {
    NativeHandleOnly,
    ExternalGraphicsContext,
    OpenGL,
    Vulkan,
};

enum class CursorMode {
    Normal,
    ConfinedToWindow,
    Relative,
    Captured,
};

struct WindowMetrics {
    int logical_width;
    int logical_height;
    int pixel_width;
    int pixel_height;
    float display_scale;
};
```

Core interface sketch:

```cpp
class IPlatformRuntime {
public:
    virtual bool initialize_video() = 0;
    virtual PlatformWindowHandle create_main_window(const WindowCreateDesc&) = 0;
    virtual void destroy_window(PlatformWindowHandle) = 0;
    virtual void pump_events(IPlatformEventSink&) = 0;
    virtual WindowMetrics window_metrics(PlatformWindowHandle) const = 0;
    virtual void set_cursor_mode(PlatformWindowHandle, CursorMode) = 0;
    virtual DisplayInfo display_for_window(PlatformWindowHandle) const = 0;
    virtual void request_fullscreen(PlatformWindowHandle, const FullscreenRequest&) = 0;
    virtual NativeHandle native_handle(PlatformWindowHandle, NativeHandleKind) = 0;
};
```

Adapter mapping:

- Existing Win32 adapter: wraps current `HWND`, `HMONITOR`, message loop,
  DirectInput, `ClipCursor`, and `SetWindowPos`.
- Future SDL3 adapter: wraps `SDL_Window*`, SDL events, SDL input state, SDL
  cursor modes, SDL display IDs, SDL native window properties, and SDL
  Vulkan/OpenGL helpers.

## First-Slice Consequence for XRA-62

The first xray-monolith slice should not rename the seam to `SdlRuntime` or
shape it around SDL types. It should introduce a neutral `PlatformRuntime`
module with a Win32 adapter. SDL3 should influence the interface by keeping:

- opaque engine window handles;
- native-handle escape hatch;
- intent-level cursor modes;
- display IDs instead of `HMONITOR`;
- logical size and pixel size;
- event pumping and input snapshots behind the module;
- renderer surface intent separate from window creation details.

`SDL_GetRendererProperties()` is intentionally not part of the recommended
core seam. It is useful if the engine adopts SDL's 2D renderer, but this engine
has custom renderer backends. The platform seam should expose native handles,
Vulkan surfaces, or OpenGL contexts explicitly instead.

Source:

- <https://wiki.libsdl.org/SDL3/SDL_GetRendererProperties>
