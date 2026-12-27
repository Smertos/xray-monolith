// Switches a real SDL window between all modes and resolutions, and checks the
// state that sizes the swapchain and the mouse area right after each request.
#include "SdlPlatformRuntime.h"
#include "xrPlatformRuntime/PlatformRuntime.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace xray::platform;

int failures = 0;

void check(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    ++failures;
}

std::string text(WindowExtent size)
{
    return std::to_string(size.width) + "x" + std::to_string(size.height);
}

const char* text(WindowMode mode)
{
    return mode == WindowMode::Windowed ? "windowed" : mode == WindowMode::Borderless ? "borderless" : "fullscreen";
}

bool near(std::uint32_t left, std::uint32_t right)
{
    // A scaled display cannot give every pixel size.
    return left <= right + 2 && right <= left + 2;
}

bool near(WindowExtent left, WindowExtent right)
{
    return near(left.width, right.width) && near(left.height, right.height);
}

class Window
{
public:
    Window() : runtime(create_sdl_platform_runtime())
    {
        if (!runtime->create_main_window({ "window mode test", 640, 480, false, WindowGraphicsCapability::None }))
        {
            std::fprintf(stderr, "no window: %s\n", SDL_GetError());
            std::exit(EXIT_FAILURE);
        }
        int count = 0;
        SDL_Window** const windows = SDL_GetWindows(&count);
        sdl = count == 1 ? windows[0] : nullptr;
        SDL_free(windows);
        check(sdl != nullptr, "the test needs exactly one window");
    }

    // Wayland shows a window, and applies its state, only when it has a picture.
    void draw()
    {
        if (SDL_Surface* const surface = SDL_GetWindowSurface(sdl))
        {
            SDL_FillSurfaceRect(surface, nullptr, 0xff204060);
            SDL_UpdateWindowSurface(sdl);
        }
    }

    void run_frames()
    {
        for (int frame = 0; frame != 10; ++frame)
        {
            draw();
            SDL_Delay(10);
            runtime->drain_events(events);
        }
    }

    // What the engine does: request, then use the observed state at once.
    WindowObservedState request(WindowMode mode, WindowExtent size)
    {
        const std::string name = std::string(text(mode)) + " " + text(size);
        check(runtime->request_window({ mode, size }), name + ": the request failed");
        const WindowObservedState now = runtime->window_state().observed;
        // Late events must not change the size again.
        run_frames();
        const WindowObservedState later = runtime->window_state().observed;
        check(now.pixel_size == later.pixel_size, name + ": " + text(now.pixel_size) +
            " after the request, but " + text(later.pixel_size) + " later");
        return later;
    }

    std::unique_ptr<PlatformRuntime> runtime;
    SDL_Window* sdl = nullptr;
    std::vector<PlatformEvent> events;
};

void check_placement(Window& window, const std::string& name)
{
    SDL_Rect usable = {};
    int x = 0, y = 0, width = 0, height = 0, top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window.sdl), &usable);
    SDL_GetWindowPosition(window.sdl, &x, &y);
    SDL_GetWindowSize(window.sdl, &width, &height);
    SDL_GetWindowBordersSize(window.sdl, &top, &left, &bottom, &right);
    check(width + left + right <= usable.w && height + top + bottom <= usable.h,
        name + ": the window is larger than the usable area");
    if (std::strcmp(SDL_GetCurrentVideoDriver(), "x11") != 0)
        return;
    check(x - left >= usable.x && y - top >= usable.y && x + width + right <= usable.x + usable.w &&
        y + height + bottom <= usable.y + usable.h, name + ": the window or its title bar is outside, at " +
        std::to_string(x) + "," + std::to_string(y));
    const int off_x = (x - left - usable.x) - (usable.x + usable.w - x - width - right);
    const int off_y = (y - top - usable.y) - (usable.y + usable.h - y - height - bottom);
    check(std::abs(off_x) <= 2 && std::abs(off_y) <= 2, name + ": the window is not centred, off by " +
        std::to_string(off_x) + "," + std::to_string(off_y));
}

void check_state(Window& window, WindowMode mode, WindowExtent size)
{
    const std::string name = std::string(text(mode)) + " " + text(size);
    const WindowObservedState state = window.request(mode, size);
    const WindowExtent desktop = window.runtime->desktop_resolution();
    if (mode == WindowMode::Windowed)
    {
        check(state.mode == WindowMode::Windowed, name + ": the window is " + text(state.mode));
        check(state.pixel_size.width <= size.width + 2 && state.pixel_size.height <= size.height + 2,
            name + ": the window has " + text(state.pixel_size));
        // Half of the desktop always fits.
        if (size.width <= desktop.width / 2 && size.height <= desktop.height / 2)
            check(near(state.pixel_size, size), name + ": the window has " + text(state.pixel_size));
        check_placement(window, name);
    }
    else if (mode == WindowMode::Borderless)
    {
        check(state.mode == WindowMode::Borderless, name + ": the window is " + text(state.mode));
        check(near(state.pixel_size, desktop), name + ": the window has " + text(state.pixel_size) +
            ", the desktop " + text(desktop));
    }
    else
    {
        SDL_Rect bounds = {};
        SDL_GetDisplayBounds(SDL_GetDisplayForWindow(window.sdl), &bounds);
        if (std::strcmp(SDL_GetCurrentVideoDriver(), "x11") == 0 && (bounds.x != 0 || bounds.y != 0))
        {
            // SDL cannot switch the mode of this display.
            check(near(state.pixel_size, desktop), name + ": the window has " + text(state.pixel_size));
            return;
        }
        // Without a list of modes, the desktop resolution is a borderless window.
        check(state.mode == WindowMode::Fullscreen || (size == desktop && state.mode == WindowMode::Borderless),
            name + ": the window is " + text(state.mode));
        check(near(state.pixel_size, size), name + ": the window has " + text(state.pixel_size));
    }
}
// Moves the window to each display in turn, like the monitor option at startup.
void check_displays(Window& window)
{
    int count = 0;
    SDL_DisplayID* const displays = SDL_GetDisplays(&count);
    const bool wayland = std::strcmp(SDL_GetCurrentVideoDriver(), "wayland") == 0;
    for (int index = count - 1; count > 1 && index >= 0; --index)
    {
        SDL_Rect bounds = {};
        SDL_GetDisplayBounds(displays[index], &bounds);
        const std::string name = "display " + std::to_string(index);
        const WindowPosition point = { bounds.x + bounds.w / 2, bounds.y + bounds.h / 2 };
        // Wayland does not let a window choose its display unless it is fullscreen.
        for (const WindowMode mode : { WindowMode::Windowed, WindowMode::Borderless })
        {
            if (wayland && mode == WindowMode::Windowed)
                continue;
            window.runtime->request_window({ mode, { 640, 360 }, 0.0f, point });
            window.run_frames();
            check(SDL_GetDisplayForWindow(window.sdl) == displays[index],
                name + ": the " + text(mode) + " window is on another display");
            if (mode == WindowMode::Windowed)
                check_placement(window, name);
        }
        const WindowExtent desktop = window.runtime->desktop_resolution();
        check(near(window.runtime->window_state().observed.pixel_size, desktop),
            name + ": borderless does not cover it");
        std::printf("%s: %s, %zu resolutions\n", name.c_str(), text(desktop).c_str(),
            window.runtime->display_resolutions().size());
        // Without a point, the window stays on its display.
        window.request(WindowMode::Windowed, { 640, 360 });
        check(wayland || SDL_GetDisplayForWindow(window.sdl) == displays[index],
            name + ": the window left it without a request");
    }
    SDL_free(displays);
}
} // namespace

int main()
{
    Window window;
    // The first request comes before the first picture, as in the engine.
    window.runtime->request_window({ WindowMode::Windowed, { 800, 450 } });
    window.run_frames();
    const std::vector<WindowExtent> resolutions = window.runtime->display_resolutions();
    const WindowExtent desktop = window.runtime->desktop_resolution();
    std::printf("driver %s, desktop %s, density %.2f, resolutions:", SDL_GetCurrentVideoDriver(),
        text(desktop).c_str(), SDL_GetWindowPixelDensity(window.sdl));
    for (const WindowExtent& size : resolutions)
        std::printf(" %s", text(size).c_str());
    std::printf("\n");
    check(std::find(resolutions.begin(), resolutions.end(), desktop) != resolutions.end(),
        "the desktop resolution is missing from the list");

    const WindowExtent small = { desktop.width / 2, desktop.height / 2 };
    // Every switch between the three modes, and a new size inside each of them.
    constexpr WindowMode Windowed = WindowMode::Windowed;
    constexpr WindowMode Borderless = WindowMode::Borderless;
    constexpr WindowMode Fullscreen = WindowMode::Fullscreen;
    const WindowExtent low = resolutions.front();
    check_state(window, Windowed, small);
    check_state(window, Borderless, small);
    check_state(window, Fullscreen, low);
    check_state(window, Windowed, small);
    check_state(window, Fullscreen, desktop);
    check_state(window, Borderless, desktop);
    check_state(window, Windowed, desktop);
    for (const WindowExtent& size : resolutions)
        check_state(window, Windowed, size);
    for (const WindowExtent& size : resolutions)
        check_state(window, Fullscreen, size);
    check_state(window, Windowed, small);

    // From a maximized window.
    SDL_MaximizeWindow(window.sdl);
    window.run_frames();
    check_state(window, Windowed, small);

    check_displays(window);
    // The last display of the loop is the first one. Its modes still work.
    check_state(window, Fullscreen, window.runtime->display_resolutions().front());
    check_state(window, Windowed, small);

    if (failures == 0)
        std::printf("window mode tests passed\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
