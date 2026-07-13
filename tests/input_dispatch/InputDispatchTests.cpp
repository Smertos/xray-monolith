#include "xrInputSystem/InputDispatcher.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace xray::input;

[[noreturn]] void fail(char const* message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void require(bool condition, char const* message)
{
    if (!condition)
        fail(message);
}

struct Snapshot
{
    bool a_down = false;
    bool b_down = false;
    bool c_down = false;
    bool a_pressed = false;
    bool b_pressed = false;
    bool a_released = false;
    bool b_released = false;
    bool a_repeated = false;
    bool focused = false;
    bool mouse_0_down = false;
    bool mouse_1_down = false;
    bool mouse_0_pressed = false;
    bool mouse_0_released = false;
    float mouse_x = 0.0f;
    float mouse_y = 0.0f;
    std::int32_t mouse_wheel = 0;
};

struct FakeDispatch
{
    struct Receiver
    {
        bool wants_text = false;
        std::function<void()> on_wants_text;
    };

    InputDispatcher dispatcher;
    InputDispatchHost host;
    Receiver receivers[3];
    int current_receiver = 1;
    std::vector<std::string> events;
    std::vector<Snapshot> publications;
    std::function<void(LegacyKeyCode)> on_press;
    std::function<void(LegacyKeyCode)> on_release;
    std::function<void(LegacyKeyCode)> on_repeat;
    std::function<void(LegacyKeyCode)> on_hold;
    std::function<void(MouseButton)> on_mouse_press;
    std::function<void(MouseButton)> on_mouse_release;
    std::function<void(MouseButton)> on_mouse_hold;
    std::function<void(std::int32_t, std::int32_t)> on_mouse_move;
    std::function<void(MouseAxis)> on_mouse_stop;
    std::function<void(InputSegmentCompletion)> on_completion;
    std::uint64_t now_ms = 0;

    FakeDispatch()
        : host{ this, &callbacks }
    {
    }

    static std::string record(char const* kind, int receiver, LegacyKeyCode key)
    {
        return std::string(kind) + ":" + std::to_string(receiver) + ":" + std::to_string(key);
    }

    static FakeDispatch& self(void* context)
    {
        return *static_cast<FakeDispatch*>(context);
    }

    static void publish(void* context, InputFrame const& frame)
    {
        FakeDispatch& fake = self(context);
        fake.publications.push_back({
            frame.is_down(PhysicalKey::A),
            frame.is_down(PhysicalKey::B),
            frame.is_down(PhysicalKey::C),
            frame.was_pressed(PhysicalKey::A),
            frame.was_pressed(PhysicalKey::B),
            frame.was_released(PhysicalKey::A),
            frame.was_released(PhysicalKey::B),
            frame.was_repeated(PhysicalKey::A),
            frame.is_focused(),
            frame.is_mouse_button_down(0),
            frame.is_mouse_button_down(1),
            frame.was_mouse_button_pressed(0),
            frame.was_mouse_button_released(0),
            frame.mouse_relative_x(),
            frame.mouse_relative_y(),
            frame.mouse_wheel_delta(),
        });
        fake.events.push_back("publish");
    }

    static void key_pressed(void* context, LegacyKeyCode key)
    {
        FakeDispatch& fake = self(context);
        int const receiver = fake.current_receiver;
        if (receiver >= 0)
            fake.events.push_back(record("press", receiver, key));
        if (fake.on_press)
            fake.on_press(key);
    }

    static void key_released(void* context, LegacyKeyCode key)
    {
        FakeDispatch& fake = self(context);
        int const receiver = fake.current_receiver;
        if (receiver >= 0)
            fake.events.push_back(record("release", receiver, key));
        if (fake.on_release)
            fake.on_release(key);
    }

    static void key_repeated(void* context, LegacyKeyCode key)
    {
        FakeDispatch& fake = self(context);
        int const receiver = fake.current_receiver;
        if (receiver >= 0)
            fake.events.push_back(record("repeat", receiver, key));
        if (fake.on_repeat)
            fake.on_repeat(key);
    }

    static void key_held(void* context, LegacyKeyCode key)
    {
        FakeDispatch& fake = self(context);
        int const receiver = fake.current_receiver;
        if (receiver >= 0)
            fake.events.push_back(record("hold", receiver, key));
        if (fake.on_hold)
            fake.on_hold(key);
    }

    static void mouse_pressed(void* context, MouseButton button)
    {
        FakeDispatch& fake = self(context);
        if (fake.current_receiver >= 0)
            fake.events.push_back(record("mouse-press", fake.current_receiver, button));
        if (fake.on_mouse_press)
            fake.on_mouse_press(button);
    }

    static void mouse_released(void* context, MouseButton button)
    {
        FakeDispatch& fake = self(context);
        if (fake.current_receiver >= 0)
            fake.events.push_back(record("mouse-release", fake.current_receiver, button));
        if (fake.on_mouse_release)
            fake.on_mouse_release(button);
    }

    static void mouse_held(void* context, MouseButton button)
    {
        FakeDispatch& fake = self(context);
        if (fake.current_receiver >= 0)
            fake.events.push_back(record("mouse-hold", fake.current_receiver, button));
        if (fake.on_mouse_hold)
            fake.on_mouse_hold(button);
    }

    static void mouse_moved(void* context, std::int32_t x, std::int32_t y)
    {
        FakeDispatch& fake = self(context);
        if (fake.current_receiver >= 0)
        {
            fake.events.push_back("mouse-move:" + std::to_string(fake.current_receiver) + ":" +
                std::to_string(x) + ":" + std::to_string(y));
        }
        if (fake.on_mouse_move)
            fake.on_mouse_move(x, y);
    }

    static void mouse_wheel(void* context, std::int32_t delta)
    {
        FakeDispatch& fake = self(context);
        if (fake.current_receiver >= 0)
        {
            fake.events.push_back("mouse-wheel:" + std::to_string(fake.current_receiver) + ":" +
                std::to_string(delta));
        }
    }

    static void mouse_stopped(void* context, MouseAxis axis)
    {
        FakeDispatch& fake = self(context);
        if (fake.current_receiver >= 0)
        {
            fake.events.push_back("mouse-stop:" + std::to_string(fake.current_receiver) + ":" +
                std::to_string(static_cast<unsigned>(axis)));
        }
        if (fake.on_mouse_stop)
            fake.on_mouse_stop(axis);
    }

    bool receiver_wants_text(int receiver)
    {
        if (receiver < 0)
            return false;
        bool const result = receivers[receiver].wants_text;
        if (receivers[receiver].on_wants_text)
            receivers[receiver].on_wants_text();
        return result;
    }

    static void text_committed(void* context, std::string const& text)
    {
        FakeDispatch& fake = self(context);
        int const pinned_receiver = fake.current_receiver;
        if (fake.receiver_wants_text(pinned_receiver))
            fake.events.push_back("text:" + std::to_string(pinned_receiver) + ":" + text);
    }

    static void text_composition(
        void* context, std::string const& text, std::int32_t start, std::int32_t length)
    {
        FakeDispatch& fake = self(context);
        int const pinned_receiver = fake.current_receiver;
        if (fake.receiver_wants_text(pinned_receiver))
        {
            fake.events.push_back("composition:" + std::to_string(pinned_receiver) + ":" + text + ":" +
                std::to_string(start) + ":" + std::to_string(length));
        }
    }

    static void ignored_text(void* context)
    {
        self(context).events.push_back("ignored-text");
    }

    static void completed(void* context, InputSegmentCompletion completion)
    {
        FakeDispatch& fake = self(context);
        fake.events.push_back("completion:" + std::to_string(completion));
        if (fake.on_completion)
            fake.on_completion(completion);
    }

    static bool wants_text(void* context)
    {
        FakeDispatch& fake = self(context);
        return fake.receiver_wants_text(fake.current_receiver);
    }

    static std::uint64_t monotonic_time_ms(void* context)
    {
        return self(context).now_ms;
    }

    static InputDispatchCallbacks const callbacks;
};

InputDispatchCallbacks const FakeDispatch::callbacks = {
    &FakeDispatch::publish,
    &FakeDispatch::key_pressed,
    &FakeDispatch::key_released,
    &FakeDispatch::key_repeated,
    &FakeDispatch::key_held,
    &FakeDispatch::text_committed,
    &FakeDispatch::text_composition,
    &FakeDispatch::ignored_text,
    &FakeDispatch::completed,
    &FakeDispatch::wants_text,
    &FakeDispatch::mouse_pressed,
    &FakeDispatch::mouse_released,
    &FakeDispatch::mouse_held,
    &FakeDispatch::mouse_moved,
    &FakeDispatch::mouse_wheel,
    &FakeDispatch::mouse_stopped,
    &FakeDispatch::monotonic_time_ms,
};

bool has(std::vector<std::string> const& events, std::string const& expected)
{
    for (std::string const& event : events)
    {
        if (event == expected)
            return true;
    }
    return false;
}

std::size_t count(std::vector<std::string> const& events, std::string const& expected)
{
    std::size_t result = 0;
    for (std::string const& event : events)
        result += event == expected;
    return result;
}

void same_segment_publishes_batch_final_state_before_fifo_callbacks()
{
    FakeDispatch fake;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::B));
    fake.dispatcher.push(InputEvent::key_released(PhysicalKey::A));
    fake.on_press = [&](LegacyKeyCode)
    {
        Snapshot const& state = fake.publications.back();
        require(!state.a_down && state.b_down && state.a_pressed && state.b_pressed && state.a_released,
            "callback did not observe same-segment batch-final keyboard state");
    };
    fake.dispatcher.end_frame(fake.host);

    std::vector<std::string> const expected = {
        "publish",
        FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::A)),
        FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::B)),
        FakeDispatch::record("release", 1, legacy_key_code(PhysicalKey::A)),
        FakeDispatch::record("hold", 1, legacy_key_code(PhysicalKey::B)),
    };
    require(fake.events == expected, "same-segment callbacks or hold did not preserve FIFO order");
}

void boundaries_preserve_outer_frame_edges()
{
    FakeDispatch fake;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.boundary();
    fake.dispatcher.flush(fake.host);
    fake.dispatcher.push(InputEvent::key_repeated(PhysicalKey::A));
    fake.dispatcher.boundary();
    fake.dispatcher.flush(fake.host);
    fake.dispatcher.push(InputEvent::key_released(PhysicalKey::A));
    fake.dispatcher.end_frame(fake.host);

    InputFrame const& frame = fake.dispatcher.frame();
    require(frame.was_pressed(PhysicalKey::A) && frame.was_repeated(PhysicalKey::A) &&
        frame.was_released(PhysicalKey::A) && !frame.is_down(PhysicalKey::A),
        "boundary reset an edge within the outer frame");
}

void disabled_delivery_publishes_state_but_suppresses_and_does_not_replay_callbacks()
{
    FakeDispatch fake;
    fake.receivers[1].wants_text = true;
    fake.dispatcher.begin_frame(false);
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.push(InputEvent::text_committed("hidden"));
    fake.dispatcher.push(InputEvent::key_repeated(PhysicalKey::A));
    fake.dispatcher.end_frame(fake.host);

    require(fake.publications.size() == 3 && fake.dispatcher.frame().is_down(PhysicalKey::A),
        "disabled delivery did not publish and retain consumed state");
    for (std::string const& event : fake.events)
        require(event == "publish", "disabled delivery emitted a callback, hold, or text event");

    fake.events.clear();
    fake.publications.clear();
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(!has(fake.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::A))) &&
        !has(fake.events, FakeDispatch::record("repeat", 1, legacy_key_code(PhysicalKey::A))) &&
        !has(fake.events, "text:1:hidden"),
        "disabled-delivery records replayed in the following frame");
}

void receiver_is_resolved_for_each_event_and_hold()
{
    FakeDispatch fake;
    fake.dispatcher.begin_frame(true);
    fake.on_press = [&](LegacyKeyCode key)
    {
        if (key == legacy_key_code(PhysicalKey::A))
            fake.current_receiver = 2;
    };
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::B));
    fake.on_hold = [&](LegacyKeyCode key)
    {
        if (key == legacy_key_code(PhysicalKey::A))
            fake.current_receiver = 1;
    };
    fake.dispatcher.end_frame(fake.host);

    require(has(fake.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::A))) &&
        has(fake.events, FakeDispatch::record("press", 2, legacy_key_code(PhysicalKey::B))) &&
        has(fake.events, FakeDispatch::record("hold", 2, legacy_key_code(PhysicalKey::A))) &&
        has(fake.events, FakeDispatch::record("hold", 1, legacy_key_code(PhysicalKey::B))),
        "receiver changes were not observed independently for events and holds");
}

void text_pins_wants_check_and_delivery_to_one_current_receiver()
{
    FakeDispatch fake;
    fake.receivers[1].wants_text = true;
    fake.receivers[1].on_wants_text = [&] { fake.current_receiver = 2; };
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::text_committed("owned"));
    fake.dispatcher.end_frame(fake.host);
    require(has(fake.events, "text:1:owned") && !has(fake.events, "text:2:owned"),
        "text ownership changed between wants check and delivery");
}

void sealed_reentrant_work_drains_once_and_unsealed_work_carries_to_next_frame()
{
    FakeDispatch sealed;
    sealed.dispatcher.begin_frame(true);
    sealed.on_press = [&](LegacyKeyCode key)
    {
        if (key == legacy_key_code(PhysicalKey::A))
        {
            sealed.dispatcher.push(InputEvent::key_pressed(PhysicalKey::B));
            sealed.dispatcher.boundary();
            sealed.dispatcher.flush(sealed.host);
        }
    };
    sealed.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    sealed.dispatcher.end_frame(sealed.host);
    require(count(sealed.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::A))) == 1 &&
        count(sealed.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::B))) == 1,
        "sealed reentrant event did not drain exactly once");

    FakeDispatch carried;
    carried.dispatcher.begin_frame(true);
    carried.on_press = [&](LegacyKeyCode key)
    {
        if (key == legacy_key_code(PhysicalKey::A))
            carried.dispatcher.push(InputEvent::key_pressed(PhysicalKey::B));
    };
    carried.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    carried.dispatcher.end_frame(carried.host);
    require(!has(carried.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::B))),
        "unsealed reentrant event leaked into the current frame");

    carried.events.clear();
    carried.on_press = {};
    carried.dispatcher.begin_frame(true);
    carried.dispatcher.push(InputEvent::key_pressed(PhysicalKey::C));
    carried.dispatcher.end_frame(carried.host);
    require(has(carried.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::B))) &&
        has(carried.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::C))) &&
        carried.publications.back().b_down && carried.publications.back().c_down &&
        !carried.dispatcher.frame().was_pressed(PhysicalKey::A) &&
        carried.dispatcher.frame().was_pressed(PhysicalKey::B) &&
        carried.dispatcher.frame().was_pressed(PhysicalKey::C),
        "unsealed reentrant event did not carry and merge into the next frame");
}

void absent_receiver_drops_delivery_without_corrupting_state()
{
    FakeDispatch fake;
    fake.current_receiver = -1;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.push(InputEvent::text_committed("nobody"));
    fake.dispatcher.end_frame(fake.host);
    require(fake.dispatcher.frame().is_down(PhysicalKey::A) && !has(fake.events, "text:-1:nobody"),
        "absent receiver corrupted state or received text");
    for (std::string const& event : fake.events)
        require(event == "publish", "absent receiver received key/text/hold callback");
}

void focus_loss_releases_in_legacy_order_gates_until_gain_and_release_all_is_idempotent()
{
    FakeDispatch fake;
    fake.receivers[1].wants_text = true;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::B));
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.end_frame(fake.host);

    fake.events.clear();
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::focus_lost());
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::C));
    fake.dispatcher.push(InputEvent::text_committed("blocked"));
    fake.dispatcher.push(InputEvent::focus_gained());
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::C));
    fake.dispatcher.end_frame(fake.host);
    std::string const release_a = FakeDispatch::record("release", 1, legacy_key_code(PhysicalKey::A));
    std::string const release_b = FakeDispatch::record("release", 1, legacy_key_code(PhysicalKey::B));
    auto release_a_at = std::find(fake.events.begin(), fake.events.end(), release_a);
    auto release_b_at = std::find(fake.events.begin(), fake.events.end(), release_b);
    require(release_a_at != fake.events.end() && release_b_at != fake.events.end() && release_a_at < release_b_at &&
        count(fake.events, FakeDispatch::record("press", 1, legacy_key_code(PhysicalKey::C))) == 1 &&
        count(fake.events, "ignored-text") == 1 && fake.dispatcher.frame().is_focused(),
        "focus loss release order, gating, or gain behavior changed");

    fake.events.clear();
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::release_all());
    fake.dispatcher.push(InputEvent::release_all());
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.end_frame(fake.host);
    require(fake.dispatcher.frame().is_focused() && fake.dispatcher.frame().is_down(PhysicalKey::A) &&
        count(fake.events, FakeDispatch::record("release", 1, legacy_key_code(PhysicalKey::C))) == 1,
        "ReleaseAll duplicated releases or changed focus/subsequent input");
}

void completions_follow_publication_and_releases_and_remain_fifo_when_nested_or_suppressed()
{
    FakeDispatch fake;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    fake.dispatcher.flush(fake.host);
    fake.events.clear();
    fake.on_completion = [&](InputSegmentCompletion token)
    {
        if (token == 11)
        {
            fake.dispatcher.push(InputEvent::focus_gained(), 12);
            fake.dispatcher.flush(fake.host);
        }
    };
    fake.dispatcher.push(InputEvent::focus_lost(), 11);
    fake.dispatcher.end_frame(fake.host);
    std::vector<std::string> const expected = {
        "publish",
        FakeDispatch::record("release", 1, legacy_key_code(PhysicalKey::A)),
        "completion:11",
        "publish",
        "completion:12",
    };
    require(fake.events == expected, "nested lifecycle completions did not follow state/release FIFO");

    FakeDispatch suppressed;
    suppressed.dispatcher.begin_frame(true);
    suppressed.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
    suppressed.dispatcher.end_frame(suppressed.host);
    suppressed.events.clear();
    suppressed.dispatcher.begin_frame(false);
    suppressed.dispatcher.push(InputEvent::focus_lost(), 21);
    suppressed.dispatcher.end_frame(suppressed.host);
    require(!suppressed.dispatcher.frame().is_down(PhysicalKey::A) &&
        suppressed.events == std::vector<std::string>({ "publish", "completion:21" }),
        "suppressed delivery dropped/reordered completion or emitted receiver callbacks");

    suppressed.events.clear();
    suppressed.publications.clear();
    suppressed.dispatcher.begin_frame(true);
    suppressed.dispatcher.end_frame(suppressed.host);
    require(suppressed.events.empty() && suppressed.publications.empty() &&
        !suppressed.dispatcher.frame().was_released(PhysicalKey::A),
        "suppressed completion token, event, or release replayed in the enabled next frame");
}

void reentrant_release_or_focus_loss_stops_remaining_stale_holds()
{
    auto exercise = [](InputEvent boundary_event, char const* message)
    {
        FakeDispatch fake;
        fake.dispatcher.begin_frame(true);
        fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::A));
        fake.dispatcher.push(InputEvent::key_pressed(PhysicalKey::B));
        fake.on_hold = [&](LegacyKeyCode key)
        {
            if (key == legacy_key_code(PhysicalKey::A))
            {
                fake.dispatcher.push(boundary_event);
                fake.dispatcher.flush(fake.host);
            }
        };
        fake.dispatcher.end_frame(fake.host);
        require(has(fake.events, FakeDispatch::record("hold", 1, legacy_key_code(PhysicalKey::A))) &&
            !has(fake.events, FakeDispatch::record("hold", 1, legacy_key_code(PhysicalKey::B))), message);
    };
    exercise(InputEvent::release_all(), "reentrant ReleaseAll did not stop stale holds");
    exercise(InputEvent::focus_lost(), "reentrant FocusLost did not stop stale holds");
}

void text_delivery_is_exclusive_to_current_willing_receiver()
{
    FakeDispatch fake;
    fake.receivers[1].wants_text = false;
    fake.receivers[2].wants_text = true;
    require(!fake.dispatcher.wants_text_input(fake.host),
        "unwilling current receiver unexpectedly requested text input");
    fake.current_receiver = 2;
    require(fake.dispatcher.wants_text_input(fake.host),
        "willing current receiver did not exclusively request text input");
    fake.current_receiver = 1;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::text_committed("rejected"));
    fake.dispatcher.flush(fake.host);
    fake.current_receiver = 2;
    fake.dispatcher.push(InputEvent::text_committed("accepted"));
    fake.dispatcher.push(InputEvent::text_composition("preedit", 1, 2));
    fake.dispatcher.end_frame(fake.host);
    require(!has(fake.events, "text:1:rejected") && has(fake.events, "text:2:accepted") &&
        has(fake.events, "composition:2:preedit:1:2"),
        "text was not exclusive to the current willing receiver");
}

void mouse_segment_publishes_final_state_before_fifo_callbacks()
{
    FakeDispatch fake;
    fake.now_ms = 10;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_button_pressed(0));
    fake.dispatcher.push(InputEvent::mouse_motion(4, -3, 40.0f, 30.0f));
    fake.dispatcher.push(InputEvent::mouse_wheel(1.0f));
    fake.dispatcher.push(InputEvent::mouse_button_released(0));
    fake.on_mouse_press = [&](MouseButton)
    {
        Snapshot const& state = fake.publications.back();
        require(!state.mouse_0_down && state.mouse_0_pressed && state.mouse_0_released &&
            state.mouse_x == 4 && state.mouse_y == -3 && state.mouse_wheel == 120,
            "mouse callback did not observe same-segment batch-final published state");
    };
    fake.dispatcher.end_frame(fake.host);

    std::vector<std::string> const expected = {
        "publish",
        FakeDispatch::record("mouse-press", 1, 0),
        "mouse-move:1:4:-3",
        "mouse-wheel:1:120",
        FakeDispatch::record("mouse-release", 1, 0),
    };
    require(fake.events == expected, "mouse callbacks did not follow publication in FIFO order");
}

void mouse_hold_uses_frame_start_snapshot_and_revalidates_each_button()
{
    FakeDispatch fake;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_button_pressed(0));
    fake.dispatcher.push(InputEvent::mouse_button_pressed(1));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        "publish",
        FakeDispatch::record("mouse-press", 1, 0),
        FakeDispatch::record("mouse-press", 1, 1),
    }), "mouse press frame emitted a hold, duplicate, or out-of-order callback");

    fake.events.clear();
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        FakeDispatch::record("mouse-hold", 1, 0),
        FakeDispatch::record("mouse-hold", 1, 1),
    }), "frame-start mouse holds were missing, duplicated, reversed, or accompanied by extra callbacks");

    fake.events.clear();
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_button_released(0));
    fake.dispatcher.push(InputEvent::mouse_button_pressed(2));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        "publish",
        FakeDispatch::record("mouse-release", 1, 0),
        FakeDispatch::record("mouse-press", 1, 2),
        FakeDispatch::record("mouse-hold", 1, 1),
    }), "mouse hold ignored frame-start state or emitted duplicate/out-of-order callbacks");

    fake.events.clear();
    fake.on_mouse_hold = [&](MouseButton button)
    {
        if (button == 1)
        {
            fake.dispatcher.push(InputEvent::release_all());
            fake.dispatcher.flush(fake.host);
        }
    };
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        FakeDispatch::record("mouse-hold", 1, 1),
        "publish",
        FakeDispatch::record("mouse-release", 1, 1),
        FakeDispatch::record("mouse-release", 1, 2),
    }), "reentrant release did not stop stale holds or emitted duplicate/out-of-order callbacks");
}

void held_mouse_button_receiver_transition_uses_holds_and_one_active_release()
{
    FakeDispatch fake;
    fake.now_ms = 100;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_button_pressed(0));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        "publish",
        FakeDispatch::record("mouse-press", 1, 0),
    }), "initial mouse press did not reach only the original receiver");

    fake.events.clear();
    fake.now_ms = 110;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.5f, -0.5f, 10.0f, 20.0f));
    fake.dispatcher.push(InputEvent::mouse_wheel(1.5f));
    fake.dispatcher.flush(fake.host);
    fake.events.clear();
    fake.current_receiver = 2;
    fake.dispatcher.receiver_transition();
    InputFrame const& transitioned = fake.dispatcher.frame();
    require(transitioned.is_mouse_button_down(0) && transitioned.mouse_relative_x() == 0.0f &&
        transitioned.mouse_relative_y() == 0.0f && transitioned.mouse_wheel_delta() == 0 &&
        transitioned.mouse_wheel_remainder() == 0.0f,
        "receiver transition changed held state or retained mouse transients");
    fake.now_ms = 200;
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        FakeDispatch::record("mouse-hold", 2, 0),
    }), "new receiver got a fabricated press, missed its frame-start hold, or received a stale stop");

    fake.events.clear();
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_button_released(0));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        "publish",
        FakeDispatch::record("mouse-release", 2, 0),
    }), "held mouse button did not release exactly once to the active receiver");
}

void receiver_transition_clears_mouse_transients_and_pending_stops()
{
    FakeDispatch fake;
    fake.now_ms = 100;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_button_pressed(0));
    fake.dispatcher.push(InputEvent::mouse_motion(7, -8, 10.0f, 20.0f));
    fake.dispatcher.push(InputEvent::mouse_wheel(1.5f));
    fake.dispatcher.flush(fake.host);

    fake.dispatcher.receiver_transition();
    InputFrame const& frame = fake.dispatcher.frame();
    require(frame.is_mouse_button_down(0) && frame.mouse_relative_x() == 0 &&
        frame.mouse_relative_y() == 0 && frame.mouse_wheel_delta() == 0 &&
        frame.mouse_wheel_remainder() == 0.0f,
        "receiver transition did not clear mouse transients while preserving held buttons");
    fake.dispatcher.end_frame(fake.host);

    fake.events.clear();
    fake.now_ms = 200;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(!has(fake.events, "mouse-stop:1:0") && !has(fake.events, "mouse-stop:1:1"),
        "receiver transition did not cancel pending per-axis mouse stops");
}

void fractional_mouse_motion_emits_only_whole_signed_legacy_deltas()
{
    FakeDispatch fake;
    fake.now_ms = 100;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.25f, -0.25f, 10.0f, 20.0f));
    fake.dispatcher.push(InputEvent::mouse_motion(0.25f, -0.25f, 10.25f, 19.75f));
    fake.dispatcher.push(InputEvent::mouse_motion(0.25f, -0.25f, 10.5f, 19.5f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish" }),
        "subpixel motion emitted a legacy callback before either axis reached one unit");
    require(fake.publications.back().mouse_x == 0.75f && fake.publications.back().mouse_y == -0.75f,
        "published neutral state did not preserve repeated signed subpixel motion");

    fake.events.clear();
    fake.now_ms = 110;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.25f, 0.0f, 10.75f, 19.5f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish", "mouse-move:1:1:0" }),
        "X remainder did not carry across frames into one exact positive legacy unit");

    fake.events.clear();
    fake.now_ms = 120;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.0f, -0.25f, 10.75f, 19.25f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish", "mouse-move:1:0:-1" }),
        "Y remainder did not carry across frames into one exact negative legacy unit");

    fake.events.clear();
    fake.now_ms = 130;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(-1.25f, 1.25f, 9.5f, 20.5f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish", "mouse-move:1:-1:1" }),
        "whole signed parts were not truncated toward zero into one exact legacy callback");

    fake.events.clear();
    fake.now_ms = 140;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.5f, -0.5f, 10.0f, 20.0f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish" }),
        "opposite-signed subpixel input was rounded away from zero");

    fake.events.clear();
    fake.now_ms = 150;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.75f, -0.75f, 10.75f, 19.25f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish", "mouse-move:1:1:-1" }),
        "signed fractional remainders did not carry into exact whole deltas");
}

void fractional_mouse_remainders_clear_on_focus_release_and_receiver_transition()
{
    auto seed_fraction = [](FakeDispatch& fake)
    {
        fake.dispatcher.begin_frame(true);
        fake.dispatcher.push(InputEvent::mouse_motion(0.75f, -0.75f, 10.0f, 20.0f));
        fake.dispatcher.end_frame(fake.host);
        fake.events.clear();
    };
    auto require_cleared = [](FakeDispatch& fake, char const* message)
    {
        fake.dispatcher.begin_frame(true);
        fake.dispatcher.push(InputEvent::mouse_motion(0.25f, -0.25f, 10.25f, 19.75f));
        fake.dispatcher.end_frame(fake.host);
        require(fake.events == std::vector<std::string>({ "publish" }), message);
    };

    {
        FakeDispatch fake;
        seed_fraction(fake);
        fake.dispatcher.begin_frame(true);
        fake.dispatcher.push(InputEvent::focus_lost());
        fake.dispatcher.push(InputEvent::focus_gained());
        fake.dispatcher.end_frame(fake.host);
        fake.events.clear();
        require_cleared(fake, "focus loss retained fractional mouse callback remainder");
    }
    {
        FakeDispatch fake;
        seed_fraction(fake);
        fake.dispatcher.begin_frame(true);
        fake.dispatcher.push(InputEvent::release_all());
        fake.dispatcher.end_frame(fake.host);
        fake.events.clear();
        require_cleared(fake, "ReleaseAll retained fractional mouse callback remainder");
    }
    {
        FakeDispatch fake;
        seed_fraction(fake);
        fake.dispatcher.receiver_transition();
        require_cleared(fake, "receiver transition retained fractional mouse callback remainder");
    }
}

void any_nonzero_subpixel_motion_restarts_its_axis_stop_deadline()
{
    FakeDispatch fake;
    fake.now_ms = 100;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.25f, -0.25f, 10.0f, 20.0f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish" }),
        "subpixel deadline seed unexpectedly emitted a legacy movement callback");

    fake.events.clear();
    fake.now_ms = 110;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(-0.125f, 0.0f, 9.875f, 20.0f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish" }),
        "opposite-signed X subpixel restart unexpectedly emitted a legacy movement callback");

    fake.events.clear();
    fake.now_ms = 120;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(0.0f, 0.25f, 10.0f, 20.25f));
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "publish" }),
        "Y subpixel restart unexpectedly emitted movement or stopped an axis in its own frame");

    fake.events.clear();
    fake.now_ms = 125;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events.empty(), "subpixel motion did not restart both pending axis deadlines");

    fake.now_ms = 134;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events.empty(), "restarted X stop deadline fired before 25ms");

    fake.now_ms = 135;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "mouse-stop:1:0" }),
        "opposite-signed X subpixel motion did not restart the X deadline to exactly 25ms");

    fake.events.clear();
    fake.now_ms = 144;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events.empty(), "restarted Y stop deadline fired before 25ms");

    fake.now_ms = 145;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "mouse-stop:1:1" }),
        "restarted Y stop deadline did not fire at exactly 25ms");
}

void mouse_stop_uses_injected_clock_per_axis_and_movement_cancels_old_deadlines()
{
    FakeDispatch fake;
    fake.now_ms = 100;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(3, 4, 10.0f, 20.0f));
    fake.dispatcher.end_frame(fake.host);
    require(!has(fake.events, "mouse-stop:1:0") && !has(fake.events, "mouse-stop:1:1"),
        "mouse stopped in the same frame as movement");

    fake.events.clear();
    fake.now_ms = 124;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events.empty(), "mouse stopped before the exact 25ms deadline");

    fake.now_ms = 125;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "mouse-stop:1:0", "mouse-stop:1:1" }),
        "both mouse axes did not stop independently at the exact 25ms deadline");

    fake.events.clear();
    fake.now_ms = 200;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(2, 3, 11.0f, 21.0f));
    fake.dispatcher.end_frame(fake.host);

    fake.events.clear();
    fake.now_ms = 220;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(5, 0, 16.0f, 21.0f));
    fake.dispatcher.end_frame(fake.host);

    fake.events.clear();
    fake.now_ms = 225;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "mouse-stop:1:1" }),
        "new X movement did not cancel only the old X deadline while Y stopped");

    fake.events.clear();
    fake.now_ms = 245;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "mouse-stop:1:0" }),
        "renewed X movement did not stop at its replacement 25ms deadline");
}

void reentrant_x_stop_revalidates_fresh_y_motion_and_replacement_deadline()
{
    FakeDispatch fake;
    fake.now_ms = 100;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_motion(3, 4, 10.0f, 20.0f));
    fake.dispatcher.end_frame(fake.host);

    fake.events.clear();
    fake.on_mouse_stop = [&](MouseAxis axis)
    {
        if (axis != MouseAxis::X)
            return;
        fake.now_ms = 130;
        fake.dispatcher.push(InputEvent::mouse_motion(0, 7, 10.0f, 27.0f));
        fake.dispatcher.boundary();
        fake.dispatcher.flush(fake.host);
    };
    fake.now_ms = 125;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({
        "mouse-stop:1:0",
        "publish",
        "mouse-move:1:0:7",
    }), "fresh reentrant Y motion was stopped using stale state during X stop callback");

    fake.on_mouse_stop = {};
    fake.events.clear();
    fake.now_ms = 154;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events.empty(), "reentrant Y movement stopped before its replacement 25ms deadline");

    fake.now_ms = 155;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events == std::vector<std::string>({ "mouse-stop:1:1" }),
        "reentrant Y movement did not stop exactly once at its replacement deadline");

    fake.events.clear();
    fake.now_ms = 200;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events.empty(), "replacement Y stop callback repeated after pending state was cleared");
}

void focus_loss_clears_mouse_state_and_cancels_pending_stops()
{
    FakeDispatch fake;
    fake.now_ms = 300;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::mouse_button_pressed(0));
    fake.dispatcher.push(InputEvent::mouse_motion(4, 5, 12.0f, 22.0f));
    fake.dispatcher.push(InputEvent::mouse_wheel(0.75f));
    fake.dispatcher.end_frame(fake.host);

    fake.events.clear();
    fake.now_ms = 330;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.push(InputEvent::focus_lost());
    fake.dispatcher.end_frame(fake.host);
    InputFrame const& lost = fake.dispatcher.frame();
    require(!lost.is_mouse_button_down(0) && lost.was_mouse_button_released(0) &&
        lost.mouse_relative_x() == 0 && lost.mouse_relative_y() == 0 &&
        lost.mouse_wheel_delta() == 0 && lost.mouse_wheel_remainder() == 0.0f,
        "focus loss did not clear mouse buttons and transients");
    require(has(fake.events, FakeDispatch::record("mouse-release", 1, 0)) &&
        !has(fake.events, "mouse-stop:1:0") && !has(fake.events, "mouse-stop:1:1"),
        "focus loss did not deliver the synthetic release or cancel pending stops");

    fake.events.clear();
    fake.now_ms = 400;
    fake.dispatcher.begin_frame(true);
    fake.dispatcher.end_frame(fake.host);
    require(fake.events.empty(), "focus-loss-cancelled mouse stops leaked into a later frame");
}
} // namespace

int main()
{
    same_segment_publishes_batch_final_state_before_fifo_callbacks();
    boundaries_preserve_outer_frame_edges();
    disabled_delivery_publishes_state_but_suppresses_and_does_not_replay_callbacks();
    receiver_is_resolved_for_each_event_and_hold();
    text_pins_wants_check_and_delivery_to_one_current_receiver();
    sealed_reentrant_work_drains_once_and_unsealed_work_carries_to_next_frame();
    absent_receiver_drops_delivery_without_corrupting_state();
    focus_loss_releases_in_legacy_order_gates_until_gain_and_release_all_is_idempotent();
    completions_follow_publication_and_releases_and_remain_fifo_when_nested_or_suppressed();
    reentrant_release_or_focus_loss_stops_remaining_stale_holds();
    text_delivery_is_exclusive_to_current_willing_receiver();
    mouse_segment_publishes_final_state_before_fifo_callbacks();
    mouse_hold_uses_frame_start_snapshot_and_revalidates_each_button();
    held_mouse_button_receiver_transition_uses_holds_and_one_active_release();
    receiver_transition_clears_mouse_transients_and_pending_stops();
    fractional_mouse_motion_emits_only_whole_signed_legacy_deltas();
    fractional_mouse_remainders_clear_on_focus_release_and_receiver_transition();
    any_nonzero_subpixel_motion_restarts_its_axis_stop_deadline();
    mouse_stop_uses_injected_clock_per_axis_and_movement_cancels_old_deadlines();
    reentrant_x_stop_revalidates_fresh_y_motion_and_replacement_deadline();
    focus_loss_clears_mouse_state_and_cancels_pending_stops();
    return EXIT_SUCCESS;
}
