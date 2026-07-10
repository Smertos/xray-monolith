#include "xrPlatformRuntime/PlatformRuntime.h"
#include "xrPlatformRuntime/PlatformRuntimeBackend.h"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <vector>

namespace
{
using namespace xray::platform;

class DeterministicBackend final : public detail::PlatformRuntimeBackend
{
public:
    WindowObservedState initial_state = {};
    WindowObservedState current_observation = {};
    WindowRequest last_request = {};
    std::deque<detail::RawPlatformEvent> queued_events;
    bool request_result = true;
    bool observation_result = true;
    bool sparse_events_after_first = false;
    std::size_t polled_event_count = 0;
    mutable std::size_t observation_count = 0;

    bool create_main_window(const WindowCreateDesc&, WindowObservedState& observed) override
    {
        current_observation = initial_state;
        observed = initial_state;
        return true;
    }

    bool request_window(const WindowRequest& request) override
    {
        last_request = request;
        return request_result;
    }

    bool observe_window(WindowObservedState& observed) const override
    {
        ++observation_count;
        if (!observation_result)
            return false;

        observed = current_observation;
        return true;
    }

    bool poll_event(detail::RawPlatformEvent& event) override
    {
        if (queued_events.empty())
            return false;

        if (sparse_events_after_first && polled_event_count != 0)
            event.type = queued_events.front().type;
        else
            event = queued_events.front();
        queued_events.pop_front();
        ++polled_event_count;
        return true;
    }

    bool set_cursor_mode(CursorMode) override { return true; }
    bool set_cursor_visible(bool) override { return true; }
    void activate_window() override {}

};

[[noreturn]] void fail(const char* message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void request_does_not_forge_observed_window_state()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state = {
        WindowMode::Windowed,
        { 8, 9 },
        { 640, 480 },
        { 1280, 960 },
        2.0f,
        true,
        false,
    };

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    WindowRequest const request = {
        WindowMode::Borderless,
        { 10, 20 },
        { 1920, 1080 },
    };
    if (!runtime->request_window(request))
        fail("window request unexpectedly failed");

    WindowState const& state = runtime->window_state();
    if (state.requested != request)
        fail("requested state did not record the engine request");
    if (state.observed != backend_view->initial_state)
        fail("request changed observed state before a platform observation");
}

void drain_preserves_order_and_per_event_window_state()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state = {
        WindowMode::Windowed,
        { 8, 9 },
        { 640, 480 },
        { 1280, 960 },
        2.0f,
        true,
        false,
    };

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    WindowObservedState observation = backend_view->initial_state;
    observation.focused = false;
    backend_view->queued_events.push_back({
        PlatformEventType::FocusLost,
        detail::WindowObservationField::Focused,
        observation,
    });

    observation.logical_size = { 800, 600 };
    backend_view->queued_events.push_back({
        PlatformEventType::WindowChanged,
        detail::WindowObservationField::LogicalSize,
        observation,
    });

    observation.pixel_size = { 1600, 1200 };
    backend_view->queued_events.push_back({
        PlatformEventType::WindowChanged,
        detail::WindowObservationField::PixelSize,
        observation,
    });

    observation.display_scale = 1.5f;
    backend_view->queued_events.push_back({
        PlatformEventType::DisplayChanged,
        detail::WindowObservationField::DisplayScale,
        observation,
    });

    observation.minimized = true;
    backend_view->queued_events.push_back({
        PlatformEventType::Minimized,
        detail::WindowObservationField::Minimized,
        observation,
    });

    observation.minimized = false;
    backend_view->queued_events.push_back({
        PlatformEventType::Restored,
        detail::WindowObservationField::Minimized,
        observation,
    });

    std::vector<PlatformEvent> events;
    runtime->drain_events(events);

    PlatformEventType const expected_types[] = {
        PlatformEventType::FocusLost,
        PlatformEventType::WindowChanged,
        PlatformEventType::WindowChanged,
        PlatformEventType::DisplayChanged,
        PlatformEventType::Minimized,
        PlatformEventType::Restored,
    };
    if (events.size() != (sizeof(expected_types) / sizeof(expected_types[0])))
        fail("event drain changed the event count");

    for (std::size_t index = 0; index < events.size(); ++index)
    {
        if (events[index].type != expected_types[index])
            fail("event drain changed platform order");
    }

    if (events[0].window.observed.focused)
        fail("focus observation was not attached to its event");
    if (events[1].window.observed.logical_size != WindowExtent{ 800, 600 } ||
        events[1].window.observed.pixel_size != WindowExtent{ 1280, 960 })
        fail("logical resize event did not retain its own state snapshot");
    if (events[2].window.observed.pixel_size != WindowExtent{ 1600, 1200 })
        fail("pixel resize event did not retain its own state snapshot");
    if (events[3].window.observed.display_scale != 1.5f)
        fail("display scale observation was lost");
    if (!events[4].window.observed.minimized || events[5].window.observed.minimized)
        fail("minimize/restore observations were collapsed");

    runtime->drain_events(events);
    if (!events.empty())
        fail("event drain did not empty the backend queue");
}

void failed_request_retains_intent_without_forging_observation()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state.logical_size = { 640, 480 };
    backend->initial_state.pixel_size = { 640, 480 };

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    backend_view->request_result = false;
    WindowRequest const denied_request = {
        WindowMode::Borderless,
        { 100, 200 },
        { 1920, 1080 },
    };
    if (runtime->request_window(denied_request))
        fail("denied backend request unexpectedly succeeded");
    if (runtime->window_state().requested != denied_request)
        fail("runtime lost requested intent after backend denial");
    if (runtime->window_state().observed.logical_size != WindowExtent{ 640, 480 })
        fail("backend denial forged observed state");
    if (backend_view->observation_count != 0)
        fail("runtime observed window state after a denied request");
}

void request_refreshes_observed_mode_without_emitting_an_event()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state.mode = WindowMode::Windowed;
    backend->initial_state.logical_size = { 640, 480 };
    backend->initial_state.pixel_size = { 640, 480 };

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    WindowRequest const request = {
        WindowMode::Borderless,
        { 0, 0 },
        { 1920, 1080 },
    };
    backend_view->current_observation.mode = WindowMode::Borderless;
    if (!runtime->request_window(request))
        fail("window request unexpectedly failed");
    if (runtime->window_state().observed.mode != WindowMode::Borderless)
        fail("runtime did not use the backend's post-request observation");

    std::vector<PlatformEvent> events;
    runtime->drain_events(events);
    if (!events.empty())
        fail("post-request observation was emitted as a synthetic event");
}

void request_observation_does_not_overtake_queued_raw_events()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state = {
        WindowMode::Windowed,
        { 8, 9 },
        { 640, 480 },
        { 1280, 960 },
        2.0f,
        true,
        false,
    };

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    WindowObservedState focus_observation = backend_view->initial_state;
    focus_observation.focused = false;
    backend_view->queued_events.push_back({
        PlatformEventType::FocusLost,
        detail::WindowObservationField::Focused,
        focus_observation,
    });

    WindowObservedState resize_observation = focus_observation;
    resize_observation.logical_size = { 800, 600 };
    backend_view->queued_events.push_back({
        PlatformEventType::WindowChanged,
        detail::WindowObservationField::LogicalSize,
        resize_observation,
    });

    backend_view->current_observation = backend_view->initial_state;
    backend_view->current_observation.mode = WindowMode::Borderless;
    WindowRequest const request = {
        WindowMode::Borderless,
        { 10, 20 },
        { 1920, 1080 },
    };
    if (!runtime->request_window(request))
        fail("window request unexpectedly failed");

    std::vector<PlatformEvent> events;
    runtime->drain_events(events);
    if (events.size() != 2 || events[0].type != PlatformEventType::FocusLost ||
        events[1].type != PlatformEventType::WindowChanged)
    {
        fail("request observation overtook or altered queued raw event order");
    }
    if (events[0].window.observed.mode != WindowMode::Borderless ||
        events[1].window.observed.mode != WindowMode::Borderless)
    {
        fail("queued events did not retain the backend-reported observed mode");
    }
}

void drain_resets_sparse_raw_events_and_terminates_text()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state.logical_size = { 640, 480 };
    backend->initial_state.pixel_size = { 640, 480 };
    backend->sparse_events_after_first = true;

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    detail::RawPlatformEvent text_event = {};
    text_event.type = PlatformEventType::TextInput;
    std::fill(text_event.text, text_event.text + sizeof(text_event.text), 'x');
    backend_view->queued_events.push_back(text_event);
    backend_view->queued_events.push_back({ PlatformEventType::None });
    backend_view->queued_events.push_back({ PlatformEventType::QuitRequested });

    std::vector<PlatformEvent> events;
    runtime->drain_events(events);
    if (events.size() != 2 || events[0].type != PlatformEventType::TextInput ||
        events[1].type != PlatformEventType::QuitRequested)
    {
        fail("sentinel filtering changed event order");
    }
    if (events[0].text[sizeof(events[0].text) - 1] != '\0')
        fail("text event was not NUL-terminated");
    if (events[1].text[0] != '\0')
        fail("raw text leaked into the next sparse event");
}
} // namespace

int main()
{
    request_does_not_forge_observed_window_state();
    drain_preserves_order_and_per_event_window_state();
    failed_request_retains_intent_without_forging_observation();
    request_refreshes_observed_mode_without_emitting_an_event();
    request_observation_does_not_overtake_queued_raw_events();
    drain_resets_sparse_raw_events_and_terminates_text();
    return EXIT_SUCCESS;
}
