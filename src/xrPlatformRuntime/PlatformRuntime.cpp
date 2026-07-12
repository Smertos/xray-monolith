#include "PlatformRuntimeBackend.h"

#include <algorithm>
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

    m_window_state.requested = {
        WindowMode::Windowed,
        observed.position,
        { desc.width, desc.height },
    };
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
    m_requested_cursor_mode = mode;
    return m_backend && m_backend->set_cursor_mode(mode);
}

CursorMode PlatformRuntime::requested_cursor_mode() const
{
    return m_requested_cursor_mode;
}

bool PlatformRuntime::set_mouse_capture(bool enabled)
{
    return m_backend && m_backend->set_mouse_capture(enabled);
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

void PlatformRuntime::activate_window()
{
    if (m_backend)
        m_backend->activate_window();
}

namespace detail
{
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
