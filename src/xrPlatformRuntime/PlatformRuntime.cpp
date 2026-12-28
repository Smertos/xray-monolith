#ifdef XR_MODULES
#include <math.h>
#include "xrPrelude.h"
import std.compat;
import xr.engine.pure2;
#endif
#ifndef XR_MODULES
#include "PlatformRuntimeBackend.h"
#endif

#include <algorithm>
#include <cmath>
#include <utility>

namespace xray
{
namespace platform
{
PlatformRuntime::PlatformRuntime(std::unique_ptr<detail::PlatformRuntimeBackend> backend)
    : m_backend(std::move(backend))
{
}

PlatformRuntime::~PlatformRuntime() = default;

bool PlatformRuntime::create_main_window(WindowCreateDesc const& desc)
{
    WindowObservedState observed = {};
    if (!m_backend || !m_backend->create_main_window(desc, observed))
        return false;

    m_window_state.requested = { WindowMode::Windowed, { desc.width, desc.height } };
    m_window_state.observed = observed;
    return true;
}

bool PlatformRuntime::request_window(WindowRequest const& request)
{
    m_window_state.requested = request;
    if (!m_backend || !m_backend->request_window(request))
        return false;

    WindowObservedState observed = {};
    if (m_backend->observe_window(observed))
        m_window_state.observed = observed;
    return true;
}

WindowState const& PlatformRuntime::window_state() const
{
    return m_window_state;
}

std::vector<WindowExtent> PlatformRuntime::display_resolutions() const
{
    std::vector<WindowExtent> resolutions;
    if (m_backend)
    {
        for (detail::DisplayMode const& mode : m_backend->display_modes())
            resolutions.push_back(mode.pixel_size);
        resolutions.push_back(m_backend->desktop_resolution());
    }
    return detail::unique_resolutions(std::move(resolutions));
}

WindowExtent PlatformRuntime::desktop_resolution() const
{
    return m_backend ? m_backend->desktop_resolution() : WindowExtent{};
}

void PlatformRuntime::drain_events(std::vector<PlatformEvent>& events)
{
    events.clear();
    if (!m_backend)
        return;

    while (true)
    {
        detail::RawPlatformEvent raw_event = {};
        if (!m_backend->poll_event(raw_event))
            break;
        if (raw_event.type == PlatformEventType::None)
            continue;

        WindowObservedState& observed = m_window_state.observed;
        if (detail::contains(raw_event.changed_fields, detail::WindowObservationField::Mode))
            observed.mode = raw_event.observed.mode;
        if (detail::contains(raw_event.changed_fields, detail::WindowObservationField::Position))
            observed.position = raw_event.observed.position;
        if (detail::contains(raw_event.changed_fields, detail::WindowObservationField::LogicalSize))
            observed.logical_size = raw_event.observed.logical_size;
        if (detail::contains(raw_event.changed_fields, detail::WindowObservationField::PixelSize))
            observed.pixel_size = raw_event.observed.pixel_size;
        if (detail::contains(raw_event.changed_fields, detail::WindowObservationField::DisplayScale))
            observed.display_scale = raw_event.observed.display_scale;
        if (detail::contains(raw_event.changed_fields, detail::WindowObservationField::Focused))
        {
            observed.focused = raw_event.observed.focused;
            if (!observed.focused)
                m_backend->set_text_input_enabled(false);
        }
        if (detail::contains(raw_event.changed_fields, detail::WindowObservationField::Minimized))
            observed.minimized = raw_event.observed.minimized;

        PlatformEvent event = {};
        event.type = raw_event.type;
        event.window = m_window_state;
        event.input = raw_event.input;
        events.push_back(event);
    }
}

bool PlatformRuntime::set_text_input_enabled(bool enabled)
{
    if (!m_backend)
        return false;
    return m_backend->set_text_input_enabled(enabled && m_window_state.observed.focused);
}

bool PlatformRuntime::set_cursor_mode(CursorMode mode)
{
    return m_backend && m_backend->set_cursor_mode(mode);
}

bool PlatformRuntime::set_cursor_visible(bool visible)
{
    return m_backend && m_backend->set_cursor_visible(visible);
}

bool PlatformRuntime::cursor_position(WindowPosition& position) const
{
    return m_backend && m_backend->cursor_position(position);
}

bool PlatformRuntime::warp_cursor(WindowPosition position)
{
    return m_backend && m_backend->warp_cursor(position);
}

bool PlatformRuntime::set_input_active(bool active)
{
    return m_backend && m_backend->set_input_active(active);
}

namespace detail
{
WindowRect fit_window(WindowRect const& usable, WindowBorders const& borders, WindowExtent size)
{
    auto const fit = [](std::int32_t start, std::uint32_t available, std::uint32_t before,
        std::uint32_t after, std::uint32_t wanted, std::int32_t& position, std::uint32_t& extent)
    {
        std::uint32_t const free = available > before + after ? available - before - after : available;
        extent = std::max<std::uint32_t>(1, std::min(wanted, free));
        position = start + static_cast<std::int32_t>(
            (free == available ? 0 : before) + (free - std::min(extent, free)) / 2);
    };

    WindowRect result = {};
    fit(usable.position.x, usable.size.width, borders.left, borders.right, size.width,
        result.position.x, result.size.width);
    fit(usable.position.y, usable.size.height, borders.top, borders.bottom, size.height,
        result.position.y, result.size.height);
    return result;
}

std::vector<WindowExtent> unique_resolutions(std::vector<WindowExtent> resolutions)
{
    resolutions.erase(std::remove_if(resolutions.begin(), resolutions.end(),
        [](WindowExtent const& size) { return size.width == 0 || size.height == 0; }), resolutions.end());
    std::sort(resolutions.begin(), resolutions.end(), [](WindowExtent const& left, WindowExtent const& right)
    {
        return left.width != right.width ? left.width < right.width : left.height < right.height;
    });
    resolutions.erase(std::unique(resolutions.begin(), resolutions.end()), resolutions.end());
    return resolutions;
}

std::size_t choose_display_mode(std::vector<DisplayMode> const& modes, WindowExtent pixel_size, float refresh_rate)
{
    std::size_t best = modes.size();
    for (std::size_t index = 0; index < modes.size(); ++index)
    {
        if (modes[index].pixel_size == pixel_size && (best == modes.size() ||
            std::abs(modes[index].refresh_rate - refresh_rate) < std::abs(modes[best].refresh_rate - refresh_rate)))
        {
            best = index;
        }
    }
    return best;
}

std::unique_ptr<PlatformRuntime> PlatformRuntimeAccess::make(std::unique_ptr<PlatformRuntimeBackend> backend)
{
    return std::unique_ptr<PlatformRuntime>(new PlatformRuntime(std::move(backend)));
}

PlatformRuntimeBackend& PlatformRuntimeAccess::backend(PlatformRuntime& runtime)
{
    return *runtime.m_backend;
}

std::unique_ptr<PlatformRuntime> make_platform_runtime(std::unique_ptr<PlatformRuntimeBackend> backend)
{
    return PlatformRuntimeAccess::make(std::move(backend));
}
} // namespace detail
} // namespace platform
} // namespace xray
