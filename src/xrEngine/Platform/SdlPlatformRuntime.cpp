#if defined(_MSC_VER) && !defined(XRAY_SDL_PLATFORM_RUNTIME_STANDALONE)
#include "stdafx.h"
#endif

#include "SdlPlatformRuntime.h"
#include "SdlCursorPolicy.h"
#include "SdlKeyboardTranslation.h"
#include "SdlMouseTranslation.h"

#include "../../xrPlatformRuntime/PlatformRuntimeBackend.h"

#include <SDL3/SDL.h>
#ifdef STATIC_RENDERER_R5
#include "SdlVulkanBridge.h"
#include "../../Layers/xrRenderPC_R5/R5VulkanCore.h"
#include <SDL3/SDL_vulkan.h>
#endif

#include <array>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace xray
{
namespace platform
{
namespace
{
constexpr SDL_WindowFlags kBaseWindowFlags = SDL_WINDOW_HIDDEN;

void log_error(char const* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    SDL_LogMessageV(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_ERROR, format, arguments);
    va_end(arguments);
}

bool fits_sdl_dimension(std::uint32_t value)
{
    return value <= static_cast<std::uint32_t>(std::numeric_limits<int>::max());
}

class SdlPlatformRuntimeBackend final : public detail::PlatformRuntimeBackend
{
public:
    ~SdlPlatformRuntimeBackend() override
    {
        if (m_window)
        {
            m_cursor_policy.set_input_active(false);
            apply_mouse_policy();
            SDL_DestroyWindow(m_window);
            m_window = nullptr;
        }

        if (SDL_WasInit(SDL_INIT_VIDEO))
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    bool create_main_window(WindowCreateDesc const& desc, WindowObservedState& observed) override
    {
        if (!fits_sdl_dimension(desc.width) || !fits_sdl_dimension(desc.height))
        {
            log_error("! SDL window dimensions exceed the platform range");
            return false;
        }

#if !defined(_WIN32)
        // Prefer native Wayland when the session exposes it, while preserving
        // an explicit user-selected SDL driver and an automatic X11 fallback.
        if (SDL_getenv("WAYLAND_DISPLAY") && !SDL_getenv("SDL_VIDEO_DRIVER"))
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
#endif

        if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        {
            log_error("! SDL video init failed: %s", SDL_GetError());
            return false;
        }

        SDL_WindowFlags flags = kBaseWindowFlags;
#ifdef STATIC_RENDERER_R5
        if (desc.graphics == WindowGraphicsCapability::Vulkan)
            flags |= SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE;
#endif

        m_window = SDL_CreateWindow(
            desc.title,
            static_cast<int>(desc.width),
            static_cast<int>(desc.height),
            flags);
        if (!m_window)
        {
            log_error("! SDL window creation failed: %s", SDL_GetError());
            return false;
        }

        if (!SDL_ShowWindow(m_window))
        {
            log_error("! SDL window show failed: %s", SDL_GetError());
            return false;
        }

        if (!query_window_state(observed))
        {
            log_error("! SDL initial window-state query failed: %s", SDL_GetError());
            return false;
        }

        m_cursor_policy.initialize_focus(observed.focused);
        apply_mouse_policy();

        return true;
    }

    bool request_window(WindowRequest const& request) override
    {
        if (!m_window || !fits_sdl_dimension(request.logical_size.width) ||
            !fits_sdl_dimension(request.logical_size.height))
        {
            return false;
        }

        bool success = true;
        if (request.mode == WindowMode::Borderless)
        {
            success = SDL_SetWindowFullscreenMode(m_window, nullptr);
            success = SDL_SetWindowFullscreen(m_window, true) && success;
        }
        else
        {
            success = SDL_SetWindowFullscreen(m_window, false);
            success = SDL_SetWindowBordered(m_window, true) && success;
            if (SDL_strcmp(SDL_GetCurrentVideoDriver(), "wayland") != 0)
                success = SDL_SetWindowPosition(m_window, request.position.x, request.position.y) && success;
            success = SDL_SetWindowSize(
                m_window,
                static_cast<int>(request.logical_size.width),
                static_cast<int>(request.logical_size.height)) && success;
        }

        // Fullscreen transitions are asynchronous on Wayland. Device creation
        // queries the drawable size immediately after this request, so wait for
        // the compositor-accepted state before creating or resizing a swapchain.
        success = success && SDL_SyncWindow(m_window);

        if (!success)
            log_error("! SDL window-state request failed: %s", SDL_GetError());

        return success;
    }

    bool observe_window(WindowObservedState& observed) const override
    {
        return query_window_state(observed);
    }

    bool poll_event(detail::RawPlatformEvent& event) override
    {
        SDL_Event sdl_event = {};
        while (SDL_PollEvent(&sdl_event))
        {
            event = {};
            switch (sdl_event.type)
            {
            case SDL_EVENT_QUIT:
                event.type = PlatformEventType::QuitRequested;
                return true;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::QuitRequested;
                return true;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                m_cursor_policy.focus_gained();
                apply_mouse_policy();
                event.type = PlatformEventType::FocusGained;
                event.changed_fields = detail::WindowObservationField::Focused;
                event.observed.focused = true;
                return true;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                apply_text_input(false);
                m_cursor_policy.focus_lost();
                apply_mouse_policy();
                event.type = PlatformEventType::FocusLost;
                event.changed_fields = detail::WindowObservationField::Focused;
                event.observed.focused = false;
                return true;
            case SDL_EVENT_WINDOW_MINIMIZED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::Minimized;
                event.changed_fields = detail::WindowObservationField::Minimized;
                event.observed.minimized = true;
                return true;
            case SDL_EVENT_WINDOW_RESTORED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::Restored;
                event.changed_fields = detail::WindowObservationField::Minimized;
                event.observed.minimized = false;
                return true;
            case SDL_EVENT_WINDOW_MOVED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::Position |
                    detail::WindowObservationField::Mode;
                event.observed.position = { sdl_event.window.data1, sdl_event.window.data2 };
                event.observed.mode = observed_mode();
                return true;
            case SDL_EVENT_WINDOW_RESIZED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::LogicalSize |
                    detail::WindowObservationField::Mode;
                event.observed.logical_size = {
                    static_cast<std::uint32_t>(sdl_event.window.data1),
                    static_cast<std::uint32_t>(sdl_event.window.data2),
                };
                event.observed.mode = observed_mode();
                return true;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::PixelSize |
                    detail::WindowObservationField::Mode;
                event.observed.pixel_size = {
                    static_cast<std::uint32_t>(sdl_event.window.data1),
                    static_cast<std::uint32_t>(sdl_event.window.data2),
                };
                event.observed.mode = observed_mode();
                return true;
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::DisplayChanged;
                return true;
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::DisplayChanged;
                event.changed_fields = detail::WindowObservationField::DisplayScale;
                event.observed.display_scale = SDL_GetWindowDisplayScale(m_window);
                return true;
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::Mode;
                event.observed.mode = WindowMode::Borderless;
                return true;
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                if (!is_main_window_event(sdl_event.window.windowID)) break;
                event.type = PlatformEventType::WindowChanged;
                event.changed_fields = detail::WindowObservationField::Mode;
                event.observed.mode = observed_mode();
                return true;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                if (!is_main_window_event(sdl_event.key.windowID)) break;
                if (auto converted = detail::convert_sdl_keyboard_event(sdl_event.key))
                {
                    event.type = PlatformEventType::Input;
                    event.input = std::move(*converted);
                    return true;
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (!is_main_window_event(sdl_event.button.windowID)) break;
                if (auto const converted = detail::convert_sdl_mouse_button_event(sdl_event.button))
                {
                    event.type = PlatformEventType::Input;
                    event.input = *converted;
                    return true;
                }
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (!is_main_window_event(sdl_event.motion.windowID)) break;
                {
                    int logical_width = 0;
                    int logical_height = 0;
                    int pixel_width = 0;
                    int pixel_height = 0;
                    if (!query_window_extents(logical_width, logical_height, pixel_width, pixel_height))
                    {
                        if (!m_reported_invalid_mouse_extents)
                        {
                            log_error("! Dropping SDL mouse motion: window extents are unavailable");
                            m_reported_invalid_mouse_extents = true;
                        }
                        break;
                    }
                    m_reported_invalid_mouse_extents = false;
                    event.type = PlatformEventType::Input;
                    event.input = detail::convert_sdl_mouse_motion_event(
                        sdl_event.motion, logical_width, logical_height, pixel_width, pixel_height);
                    return true;
                }
            case SDL_EVENT_MOUSE_WHEEL:
                if (!is_main_window_event(sdl_event.wheel.windowID)) break;
                if (auto const converted = detail::convert_sdl_mouse_wheel_event(sdl_event.wheel))
                {
                    event.type = PlatformEventType::Input;
                    event.input = *converted;
                    return true;
                }
                break;
            case SDL_EVENT_TEXT_INPUT:
                if (!is_main_window_event(sdl_event.text.windowID)) break;
                event.type = PlatformEventType::Input;
                event.input = input::InputEvent::text_committed(sdl_event.text.text ? sdl_event.text.text : "");
                return true;
            case SDL_EVENT_TEXT_EDITING:
                if (!is_main_window_event(sdl_event.edit.windowID)) break;
                event.type = PlatformEventType::Input;
                event.input = input::InputEvent::text_composition(
                    sdl_event.edit.text ? sdl_event.edit.text : "", sdl_event.edit.start, sdl_event.edit.length);
                return true;
            default:
                break;
            }
        }

        return false;
    }

    bool set_text_input_enabled(bool enabled) override
    {
        if (!m_window)
            return false;

        m_text_input_requested = enabled;
        bool const focused = (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
        return apply_text_input(m_text_input_requested && focused);
    }

    bool apply_text_input(bool enabled)
    {
        if (enabled == m_text_input_effective)
            return true;

        bool const success = enabled ? SDL_StartTextInput(m_window) : SDL_StopTextInput(m_window);
        if (success)
            m_text_input_effective = enabled;
        else
            log_error("! SDL text-input mode change failed: %s", SDL_GetError());
        return success;
    }

    bool set_cursor_mode(CursorMode mode) override
    {
        m_cursor_policy.request_mode(mode);
        return apply_mouse_policy();
    }

    bool set_cursor_visible(bool visible) override
    {
        m_cursor_policy.request_visibility(visible);
        return apply_mouse_policy();
    }

    bool cursor_position(WindowPosition& position) const override
    {
        if (!m_window)
            return false;

        float x = 0.0f;
        float y = 0.0f;
        SDL_GetMouseState(&x, &y);
        int logical_width = 0;
        int logical_height = 0;
        int pixel_width = 0;
        int pixel_height = 0;
        if (!query_window_extents(logical_width, logical_height, pixel_width, pixel_height))
            return false;
        position = {
            detail::mouse_coordinate(detail::engine_client_coordinate(x, logical_width, pixel_width)),
            detail::mouse_coordinate(detail::engine_client_coordinate(y, logical_height, pixel_height)),
        };
        return true;
    }

    bool warp_cursor(WindowPosition position) override
    {
        if (!m_window)
            return false;
        int logical_width = 0;
        int logical_height = 0;
        int pixel_width = 0;
        int pixel_height = 0;
        if (!query_window_extents(logical_width, logical_height, pixel_width, pixel_height))
            return false;
        SDL_WarpMouseInWindow(m_window,
            detail::sdl_window_coordinate(static_cast<float>(position.x), logical_width, pixel_width),
            detail::sdl_window_coordinate(static_cast<float>(position.y), logical_height, pixel_height));
        return true;
    }

    bool set_input_active(bool active) override
    {
        m_cursor_policy.set_input_active(active);
        return apply_mouse_policy();
    }

    void* win32_native_window_handle() const
    {
        if (!m_window)
            return nullptr;

#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
        SDL_PropertiesID const properties = SDL_GetWindowProperties(m_window);
        return SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#else
        return nullptr;
#endif
    }

#ifdef STATIC_RENDERER_R5
    bool r5_vulkan_instance_extensions(std::vector<char const*>& extensions) const
    {
        std::uint32_t count = 0;
        char const* const* names = SDL_Vulkan_GetInstanceExtensions(&count);
        if (!names || count == 0)
        {
            log_error("! R5 SDL Vulkan extension query failed: %s", SDL_GetError());
            return false;
        }
        extensions.assign(names, names + count);
        return true;
    }

    bool r5_create_vulkan_surface(VkInstance instance, VkSurfaceKHR& surface) const
    {
        surface = VK_NULL_HANDLE;
        if (!m_window || !SDL_Vulkan_CreateSurface(m_window, instance, nullptr, &surface))
        {
            log_error("! R5 SDL Vulkan surface creation failed: %s", SDL_GetError());
            return false;
        }
        return true;
    }

    void r5_destroy_vulkan_surface(VkInstance instance, VkSurfaceKHR surface) const
    {
        if (surface != VK_NULL_HANDLE)
            SDL_Vulkan_DestroySurface(instance, surface, nullptr);
    }
#endif

private:
    bool apply_mouse_policy()
    {
        if (!m_window)
            return false;

        detail::SdlEffectiveCursorPolicy const policy = m_cursor_policy.effective();

        bool success = SDL_SetWindowRelativeMouseMode(m_window, policy.relative);
        success = SDL_SetWindowMouseGrab(m_window, policy.grabbed) && success;
        success = (policy.visible ? SDL_ShowCursor() : SDL_HideCursor()) && success;
        if (!success)
            log_error("! SDL mouse-policy change failed: %s", SDL_GetError());
        return success;
    }

    bool is_main_window_event(SDL_WindowID id) const
    {
        return m_window && id == SDL_GetWindowID(m_window);
    }

    bool query_window_extents(int& logical_width, int& logical_height, int& pixel_width, int& pixel_height) const
    {
        logical_width = logical_height = pixel_width = pixel_height = 0;
        return m_window && SDL_GetWindowSize(m_window, &logical_width, &logical_height) &&
            SDL_GetWindowSizeInPixels(m_window, &pixel_width, &pixel_height) &&
            logical_width > 0 && logical_height > 0 && pixel_width > 0 && pixel_height > 0;
    }

    WindowMode observed_mode() const
    {
        SDL_WindowFlags const flags = SDL_GetWindowFlags(m_window);
        return (flags & (SDL_WINDOW_BORDERLESS | SDL_WINDOW_FULLSCREEN)) != 0 ?
            WindowMode::Borderless : WindowMode::Windowed;
    }

    bool query_window_state(WindowObservedState& observed) const
    {
        int x = 0;
        int y = 0;
        int logical_width = 0;
        int logical_height = 0;
        int pixel_width = 0;
        int pixel_height = 0;
        if (!SDL_GetWindowPosition(m_window, &x, &y) ||
            !SDL_GetWindowSize(m_window, &logical_width, &logical_height) ||
            !SDL_GetWindowSizeInPixels(m_window, &pixel_width, &pixel_height))
        {
            return false;
        }

        float const display_scale = SDL_GetWindowDisplayScale(m_window);
        if (display_scale <= 0.0f || logical_width < 0 || logical_height < 0 ||
            pixel_width < 0 || pixel_height < 0)
        {
            return false;
        }

        SDL_WindowFlags const flags = SDL_GetWindowFlags(m_window);
        observed = {
            observed_mode(),
            { x, y },
            { static_cast<std::uint32_t>(logical_width), static_cast<std::uint32_t>(logical_height) },
            { static_cast<std::uint32_t>(pixel_width), static_cast<std::uint32_t>(pixel_height) },
            display_scale,
            (flags & SDL_WINDOW_INPUT_FOCUS) != 0,
            (flags & SDL_WINDOW_MINIMIZED) != 0,
        };
        return true;
    }

private:
    SDL_Window* m_window = nullptr;
    bool m_text_input_requested = false;
    bool m_text_input_effective = false;
    bool m_reported_invalid_mouse_extents = false;
    detail::SdlCursorPolicy m_cursor_policy;
};

#ifdef STATIC_RENDERER_R5
class SdlR5VulkanSurfaceProvider final : public render::r5::VulkanSurfaceProvider
{
public:
    explicit SdlR5VulkanSurfaceProvider(PlatformRuntime& runtime) noexcept : m_runtime(runtime) {}

    PFN_vkGetInstanceProcAddr get_instance_proc_addr() noexcept override
    {
        SDL_FunctionPointer const loader = SDL_Vulkan_GetVkGetInstanceProcAddr();
        if (!loader)
        {
            fail(SDL_GetError());
            return nullptr;
        }
        clear_error();
        return reinterpret_cast<PFN_vkGetInstanceProcAddr>(loader);
    }

    bool required_instance_extensions(std::vector<char const*>& extensions) noexcept override
    {
        try
        {
            auto* backend = sdl_backend();
            if (!backend)
                return fail("PlatformRuntime is not backed by SDL");
            if (!backend->r5_vulkan_instance_extensions(extensions))
                return fail(SDL_GetError());
            clear_error();
            return true;
        }
        catch (...)
        {
            return fail("Host memory allocation failed while querying SDL Vulkan extensions");
        }
    }

    bool create_surface(VkInstance instance, VkSurfaceKHR& surface) noexcept override
    {
        try
        {
            auto* backend = sdl_backend();
            if (!backend)
                return fail("PlatformRuntime is not backed by SDL");
            if (!backend->r5_create_vulkan_surface(instance, surface))
                return fail(SDL_GetError());
            clear_error();
            return true;
        }
        catch (...)
        {
            return fail("Unexpected failure while creating the SDL Vulkan surface");
        }
    }

    void destroy_surface(VkInstance instance, VkSurfaceKHR surface) noexcept override
    {
        if (auto* backend = sdl_backend())
            backend->r5_destroy_vulkan_surface(instance, surface);
    }

    char const* error_string() const noexcept override
    {
        return m_error[0] ? m_error.data() : "SDL Vulkan surface provider failed";
    }

private:
    SdlPlatformRuntimeBackend* sdl_backend() const noexcept
    {
        return dynamic_cast<SdlPlatformRuntimeBackend*>(&detail::PlatformRuntimeAccess::backend(m_runtime));
    }

    void clear_error() noexcept
    {
        m_error[0] = '\0';
    }

    bool fail(char const* message) noexcept
    {
        std::snprintf(m_error.data(), m_error.size(), "%s",
            message && *message ? message : "SDL Vulkan operation failed");
        return false;
    }

    PlatformRuntime& m_runtime;
    std::array<char, 256> m_error = {};
};
#endif
} // namespace

std::unique_ptr<PlatformRuntime> create_sdl_platform_runtime()
{
    return detail::make_platform_runtime(std::make_unique<SdlPlatformRuntimeBackend>());
}

void* win32_native_window_handle(PlatformRuntime& runtime)
{
    auto* backend = dynamic_cast<SdlPlatformRuntimeBackend*>(&detail::PlatformRuntimeAccess::backend(runtime));
    return backend ? backend->win32_native_window_handle() : nullptr;
}

#ifdef STATIC_RENDERER_R5
std::unique_ptr<render::r5::VulkanSurfaceProvider> create_sdl_r5_vulkan_surface_provider(
    PlatformRuntime& runtime)
{
    auto* backend = dynamic_cast<SdlPlatformRuntimeBackend*>(&detail::PlatformRuntimeAccess::backend(runtime));
    if (!backend)
    {
        log_error("R5 Vulkan surface provider requires the SDL PlatformRuntime backend");
        return {};
    }
    return std::make_unique<SdlR5VulkanSurfaceProvider>(runtime);
}
#endif
} // namespace platform
} // namespace xray
