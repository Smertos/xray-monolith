#include "xrPlatformRuntime/PlatformRuntime.h"
#include "xrPlatformRuntime/PlatformRuntimeBackend.h"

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
    mutable std::size_t cursor_position_request_count = 0;
    std::vector<bool> text_input_requests;
    std::vector<CursorMode> cursor_mode_requests;
    std::vector<bool> cursor_visibility_requests;
    std::vector<WindowPosition> cursor_warp_requests;
    std::vector<bool> input_active_requests;
    bool cursor_mode_result = true;
    bool cursor_visibility_result = true;
    bool cursor_position_result = true;
    bool cursor_warp_result = true;
    bool input_active_result = true;
    WindowPosition cursor_position_value = {};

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

    bool set_cursor_mode(CursorMode mode) override
    {
        cursor_mode_requests.push_back(mode);
        return cursor_mode_result;
    }
    bool set_cursor_visible(bool visible) override
    {
        cursor_visibility_requests.push_back(visible);
        return cursor_visibility_result;
    }
    bool cursor_position(WindowPosition& position) const override
    {
        ++cursor_position_request_count;
        if (!cursor_position_result)
            return false;
        position = cursor_position_value;
        return true;
    }
    bool warp_cursor(WindowPosition position) override
    {
        cursor_warp_requests.push_back(position);
        return cursor_warp_result;
    }
    bool set_input_active(bool active) override
    {
        input_active_requests.push_back(active);
        return input_active_result;
    }
    bool set_text_input_enabled(bool enabled) override
    {
        text_input_requests.push_back(enabled);
        return true;
    }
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

void windows_are_centred_inside_the_usable_area()
{
    using detail::fit_window;
    // A panel of 40 at the top, a title bar of 30 and side borders of 2.
    detail::WindowRect const usable = { { 0, 40 }, { 1920, 1040 } };
    detail::WindowBorders const borders = { 2, 30, 2, 2 };
    detail::WindowRect const small = fit_window(usable, borders, { 1280, 720 });
    if (small.size != WindowExtent{ 1280, 720 } || small.position != WindowPosition{ 320, 214 })
        fail("a window that fits is not centred with its borders");
    detail::WindowRect const large = fit_window(usable, borders, { 1920, 1080 });
    if (large.size != WindowExtent{ 1916, 1008 } || large.position != WindowPosition{ 2, 70 })
        fail("a window that is too large was not shrunk to the usable area");
    detail::WindowRect const left_display = fit_window({ { -2560, -200 }, { 2560, 1440 } }, {}, { 1600, 900 });
    if (left_display.position != WindowPosition{ -2080, 70 })
        fail("a display left of the primary one is placed wrongly");
    detail::WindowRect const tiny = fit_window({ {}, { 100, 20 } }, borders, { 1280, 720 });
    if (tiny.size.width == 0 || tiny.size.height == 0)
        fail("a tiny display gave an empty window");
}

void resolutions_and_display_modes_are_chosen()
{
    std::vector<WindowExtent> const unique = detail::unique_resolutions(
        { { 1920, 1080 }, { 1280, 720 }, { 0, 0 }, { 1920, 1080 }, { 1280, 1024 }, { 800, 600 } });
    if (unique != std::vector<WindowExtent>{ { 800, 600 }, { 1280, 720 }, { 1280, 1024 }, { 1920, 1080 } })
        fail("resolutions are not unique and ascending");

    std::vector<detail::DisplayMode> const modes = {
        { { 1920, 1080 }, 60.0f }, { { 1920, 1080 }, 143.98f }, { { 1920, 1080 }, 119.88f }, { { 1280, 720 }, 59.94f } };
    if (detail::choose_display_mode(modes, { 1920, 1080 }, 144.0f) != 1 ||
        detail::choose_display_mode(modes, { 1920, 1080 }, 60.0f) != 0 ||
        detail::choose_display_mode(modes, { 1280, 720 }, 144.0f) != 3)
        fail("the closest refresh rate was not chosen");
    if (detail::choose_display_mode(modes, { 1366, 768 }, 60.0f) != modes.size())
        fail("a missing resolution gave a mode");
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

void drain_resets_sparse_raw_events_without_leaking_input_payloads()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state.logical_size = { 640, 480 };
    backend->initial_state.pixel_size = { 640, 480 };
    backend->sparse_events_after_first = true;

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    detail::RawPlatformEvent input_event = {};
    input_event.type = PlatformEventType::Input;
    input_event.input = xray::input::InputEvent::text_committed(std::string(96, 'x'));
    backend_view->queued_events.push_back(input_event);
    backend_view->queued_events.push_back({ PlatformEventType::None });
    backend_view->queued_events.push_back({ PlatformEventType::QuitRequested });

    std::vector<PlatformEvent> events;
    runtime->drain_events(events);
    if (events.size() != 2 || events[0].type != PlatformEventType::Input ||
        events[1].type != PlatformEventType::QuitRequested)
    {
        fail("sentinel filtering changed event order");
    }
    if (events[0].input.type != xray::input::InputEventType::TextCommitted ||
        events[0].input.text != std::string(96, 'x'))
    {
        fail("owned text input was truncated or changed during sparse polling");
    }
    if (events[1].input.type != xray::input::InputEventType::KeyPressed ||
        events[1].input.key != xray::input::PhysicalKey::Unknown ||
        !events[1].input.text.empty())
    {
        fail("raw input payload leaked into the next sparse platform event");
    }
}

void drain_preserves_mixed_neutral_input_fifo_and_owned_text()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state.logical_size = { 640, 480 };
    backend->initial_state.pixel_size = { 640, 480 };

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    std::string long_text(80, 'x');
    detail::RawPlatformEvent key_down = {};
    key_down.type = PlatformEventType::Input;
    key_down.input = xray::input::InputEvent::key_pressed(xray::input::PhysicalKey::A);
    detail::RawPlatformEvent text_commit = {};
    text_commit.type = PlatformEventType::Input;
    text_commit.input = xray::input::InputEvent::text_committed(long_text);
    detail::RawPlatformEvent composition = {};
    composition.type = PlatformEventType::Input;
    composition.input = xray::input::InputEvent::text_composition("composition", 2, 4);
    detail::RawPlatformEvent key_repeat = {};
    key_repeat.type = PlatformEventType::Input;
    key_repeat.input = xray::input::InputEvent::key_repeated(xray::input::PhysicalKey::A);
    detail::RawPlatformEvent key_up = {};
    key_up.type = PlatformEventType::Input;
    key_up.input = xray::input::InputEvent::key_released(xray::input::PhysicalKey::A);

    backend_view->queued_events.push_back(key_down);
    backend_view->queued_events.push_back(text_commit);
    backend_view->queued_events.push_back(composition);
    backend_view->queued_events.push_back(key_repeat);
    backend_view->queued_events.push_back(key_up);
    long_text.assign("mutated after enqueue");

    std::vector<PlatformEvent> events;
    runtime->drain_events(events);
    if (events.size() != 5)
        fail("mixed neutral input drain changed the event count");
    if (events[0].input.type != xray::input::InputEventType::KeyPressed ||
        events[1].input.type != xray::input::InputEventType::TextCommitted ||
        events[2].input.type != xray::input::InputEventType::TextComposition ||
        events[3].input.type != xray::input::InputEventType::KeyRepeated ||
        events[4].input.type != xray::input::InputEventType::KeyReleased)
    {
        fail("mixed neutral input drain changed SDL FIFO order");
    }
    if (events[1].input.text != std::string(80, 'x'))
        fail("neutral text commit was truncated or did not own its payload");
    if (events[2].input.text != "composition" ||
        events[2].input.selection_start_codepoints != 2 ||
        events[2].input.selection_length_codepoints != 4)
    {
        fail("neutral composition payload or selection range changed in transit");
    }
}

void text_input_session_is_focus_gated_and_focus_loss_stops_it()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend->initial_state.logical_size = { 640, 480 };
    backend->initial_state.pixel_size = { 640, 480 };
    backend->initial_state.focused = false;

    auto runtime = detail::make_platform_runtime(std::move(backend));
    if (!runtime->create_main_window({ "test", 640, 480, false }))
        fail("window creation unexpectedly failed");

    if (!runtime->set_text_input_enabled(true) ||
        backend_view->text_input_requests != std::vector<bool>{ false })
    {
        fail("unfocused text request was not forwarded as an explicit disable");
    }

    WindowObservedState focused = backend_view->initial_state;
    focused.focused = true;
    backend_view->queued_events.push_back({
        PlatformEventType::FocusGained,
        detail::WindowObservationField::Focused,
        focused,
    });
    std::vector<PlatformEvent> events;
    runtime->drain_events(events);
    if (backend_view->text_input_requests != std::vector<bool>{ false })
        fail("focus gain automatically enabled text input without a current owner request");

    if (!runtime->set_text_input_enabled(true) ||
        backend_view->text_input_requests != std::vector<bool>({ false, true }))
    {
        fail("focused text owner could not enable the platform text-input session");
    }

    WindowObservedState unfocused = focused;
    unfocused.focused = false;
    backend_view->queued_events.push_back({
        PlatformEventType::FocusLost,
        detail::WindowObservationField::Focused,
        unfocused,
    });
    detail::RawPlatformEvent text_after_loss = {};
    text_after_loss.type = PlatformEventType::Input;
    text_after_loss.input = xray::input::InputEvent::text_committed("after-loss");
    backend_view->queued_events.push_back(text_after_loss);
    runtime->drain_events(events);
    if (backend_view->text_input_requests != std::vector<bool>({ false, true, false }))
        fail("focus loss did not stop the active platform text-input session");
    if (events.size() != 2 || events[0].type != PlatformEventType::FocusLost ||
        events[1].type != PlatformEventType::Input || events[1].input.text != "after-loss")
    {
        fail("focus loss reordered or dropped the immediately following backend text event");
    }

    backend_view->queued_events.push_back({
        PlatformEventType::FocusGained,
        detail::WindowObservationField::Focused,
        focused,
    });
    detail::RawPlatformEvent text_after_gain = {};
    text_after_gain.type = PlatformEventType::Input;
    text_after_gain.input = xray::input::InputEvent::text_committed("after-gain");
    backend_view->queued_events.push_back(text_after_gain);
    runtime->drain_events(events);
    if (backend_view->text_input_requests != std::vector<bool>({ false, true, false }))
        fail("focus gain restarted text input without explicit current authorization");
    if (events.size() != 2 || events[0].type != PlatformEventType::FocusGained ||
        events[1].type != PlatformEventType::Input || events[1].input.text != "after-gain")
    {
        fail("focus gain reordered or dropped the immediately following backend text event");
    }

    if (!runtime->set_text_input_enabled(true) ||
        backend_view->text_input_requests != std::vector<bool>({ false, true, false, true }))
    {
        fail("explicit authorization after focus recovery did not restore text input");
    }
}

void cursor_modes_delegate_exact_values_and_propagate_failures()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    auto runtime = detail::make_platform_runtime(std::move(backend));

    CursorMode const modes[] = {
        CursorMode::Normal,
        CursorMode::ConfinedToWindow,
        CursorMode::Relative,
    };
    for (CursorMode mode : modes)
    {
        if (!runtime->set_cursor_mode(mode))
            fail("cursor mode request unexpectedly failed");
    }
    if (backend_view->cursor_mode_requests !=
        std::vector<CursorMode>({ CursorMode::Normal, CursorMode::ConfinedToWindow, CursorMode::Relative }))
        fail("cursor modes were not delegated to the platform backend in order");

    backend_view->cursor_mode_result = false;
    if (runtime->set_cursor_mode(CursorMode::ConfinedToWindow))
        fail("failed cursor-mode backend operation unexpectedly succeeded");
    if (backend_view->cursor_mode_requests !=
        std::vector<CursorMode>({ CursorMode::Normal, CursorMode::ConfinedToWindow,
            CursorMode::Relative, CursorMode::ConfinedToWindow }))
    {
        fail("failed cursor-mode request was not delegated exactly");
    }
}

void mouse_platform_operations_delegate_values_results_and_positions()
{
    auto backend = std::make_unique<DeterministicBackend>();
    auto* backend_view = backend.get();
    backend_view->cursor_position_value = { -17, 2048 };
    auto runtime = detail::make_platform_runtime(std::move(backend));

    if (!runtime->set_cursor_visible(false) || !runtime->set_cursor_visible(true) ||
        backend_view->cursor_visibility_requests != std::vector<bool>({ false, true }))
    {
        fail("cursor visibility requests were not delegated exactly");
    }
    if (!runtime->set_input_active(true) || !runtime->set_input_active(false) ||
        backend_view->input_active_requests != std::vector<bool>({ true, false }))
    {
        fail("input activation requests were not delegated exactly");
    }

    WindowPosition observed = { 9, 10 };
    if (!runtime->cursor_position(observed) || observed != WindowPosition{ -17, 2048 })
        fail("cursor position query did not return the backend's client-relative position");

    WindowPosition const target = { 321, -45 };
    if (!runtime->warp_cursor(target) ||
        backend_view->cursor_warp_requests != std::vector<WindowPosition>{ target })
    {
        fail("cursor warp did not delegate the exact client-relative position");
    }

    backend_view->cursor_visibility_result = false;
    backend_view->cursor_position_result = false;
    backend_view->cursor_warp_result = false;
    backend_view->input_active_result = false;
    observed = { 77, 88 };
    if (runtime->set_cursor_visible(false) || runtime->cursor_position(observed) ||
        runtime->warp_cursor({ 1, 2 }) ||
        runtime->set_input_active(true))
    {
        fail("failed mouse backend operation unexpectedly succeeded");
    }
    if (observed != WindowPosition{ 77, 88 })
        fail("failed cursor query forged a position");
    if (backend_view->cursor_visibility_requests != std::vector<bool>({ false, true, false }) ||
        backend_view->cursor_position_request_count != 2 ||
        backend_view->cursor_warp_requests !=
            std::vector<WindowPosition>({ target, WindowPosition{ 1, 2 } }) ||
        backend_view->input_active_requests != std::vector<bool>({ true, false, true }))
    {
        fail("failed mouse operation was not delegated with its exact arguments");
    }
}

void null_backend_operations_fail_safely()
{
    auto runtime = detail::make_platform_runtime(nullptr);
    WindowPosition position = { 7, 8 };
    if (runtime->create_main_window({ "test", 640, 480, false }))
        fail("null backend unexpectedly created a window");
    if (runtime->request_window({}))
        fail("null backend unexpectedly accepted a window request");
    if (runtime->set_text_input_enabled(true) ||
        runtime->set_cursor_mode(CursorMode::Relative) ||
        runtime->set_cursor_visible(true) || runtime->cursor_position(position) ||
        runtime->warp_cursor({ 1, 2 }) || runtime->set_input_active(true))
    {
        fail("null backend unexpectedly accepted a platform operation");
    }
    if (position != WindowPosition{ 7, 8 })
        fail("null backend forged a cursor position");
    std::vector<PlatformEvent> events = { { PlatformEventType::QuitRequested } };
    runtime->drain_events(events);
    if (!events.empty())
        fail("null backend drain retained stale caller events");
}
} // namespace

int main()
{
    windows_are_centred_inside_the_usable_area();
    resolutions_and_display_modes_are_chosen();
    request_does_not_forge_observed_window_state();
    drain_preserves_order_and_per_event_window_state();
    failed_request_retains_intent_without_forging_observation();
    request_refreshes_observed_mode_without_emitting_an_event();
    request_observation_does_not_overtake_queued_raw_events();
    drain_resets_sparse_raw_events_without_leaking_input_payloads();
    drain_preserves_mixed_neutral_input_fifo_and_owned_text();
    text_input_session_is_focus_gated_and_focus_loss_stops_it();
    cursor_modes_delegate_exact_values_and_propagate_failures();
    mouse_platform_operations_delegate_values_results_and_positions();
    null_backend_operations_fail_safely();
    return EXIT_SUCCESS;
}
