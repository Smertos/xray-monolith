#include "xrInputSystem/InputSystem.h"
#include "xrInputSystem/LegacyTextEncoding.h"
#include "xrInputContract/InputCodes.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{
using namespace xray::input;

[[noreturn]] void fail(const char* message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void legacy_async_key_codes_classify_keyboard_mouse_and_unknown_ranges()
{
    if (is_legacy_async_keyboard_code(-1) || !is_legacy_async_keyboard_code(0) ||
        !is_legacy_async_keyboard_code(255) || is_legacy_async_keyboard_code(256))
    {
        fail("legacy async keyboard bounds accepted a negative or missed an endpoint");
    }

    if (legacy_async_mouse_button_index(256) != -1 ||
        legacy_async_mouse_button_index(MOUSE_1 - 1) != -1)
    {
        fail("legacy async mouse classification admitted the keyboard/mouse gap");
    }
    for (int button = 0; button < 8; ++button)
    {
        if (legacy_async_mouse_button_index(MOUSE_1 + button) != button)
            fail("legacy async mouse classification changed a button 1-8 identity");
    }
    if (legacy_async_mouse_button_index(MOUSE_8 + 1) != -1 ||
        legacy_async_mouse_button_index(0x7fffffff) != -1)
    {
        fail("legacy async mouse classification admitted an oversized code");
    }
}

void physical_key_press_preserves_legacy_identity_and_frame_edges()
{
    InputSystem input;
    input.advance_frame({ InputEvent::key_pressed(PhysicalKey::A) });

    InputFrame const& frame = input.frame();
    if (legacy_key_code(PhysicalKey::A) != 0x1e)
        fail("physical A did not preserve the existing DIK_A identity");
    if (!frame.is_down(PhysicalKey::A) || !frame.was_pressed(PhysicalKey::A) ||
        frame.was_released(PhysicalKey::A))
    {
        fail("physical A did not expose deterministic down/pressed frame state");
    }
    if (frame.ordered_events().size() != 1 ||
        frame.ordered_events()[0].type != InputEventType::KeyPressed ||
        frame.ordered_events()[0].key != PhysicalKey::A)
    {
        fail("physical A press did not remain an ordered stable-key event");
    }
    if (frame.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::A })
        fail("newly pressed physical A was not held in the same frame");
}

void simultaneous_edges_keep_arrival_order_while_held_keys_use_legacy_order()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::key_pressed(PhysicalKey::B),
        InputEvent::key_pressed(PhysicalKey::A),
    });

    InputFrame const& pressed = input.frame();
    if (legacy_key_code(PhysicalKey::B) != 0x30)
        fail("physical B did not preserve the existing DIK_B identity");
    if (pressed.ordered_events().size() != 2 ||
        pressed.ordered_events()[0].key != PhysicalKey::B ||
        pressed.ordered_events()[1].key != PhysicalKey::A)
    {
        fail("simultaneous presses did not retain platform arrival order");
    }
    if (pressed.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::A, PhysicalKey::B })
        fail("held keys did not use ascending legacy identity order");

    input.advance_frame({ InputEvent::key_released(PhysicalKey::A) });
    InputFrame const& released = input.frame();
    if (released.is_down(PhysicalKey::A) || !released.was_released(PhysicalKey::A) ||
        released.was_pressed(PhysicalKey::A))
    {
        fail("A release did not expose deterministic release/frame state");
    }
    if (!released.is_down(PhysicalKey::B) || released.was_pressed(PhysicalKey::B) ||
        released.was_released(PhysicalKey::B))
    {
        fail("a new frame did not retain B held state while clearing B edges");
    }
    if (released.ordered_events().size() != 1 ||
        released.ordered_events()[0].type != InputEventType::KeyReleased ||
        released.ordered_events()[0].key != PhysicalKey::A)
    {
        fail("A release was not the sole ordered edge in its frame");
    }
    if (released.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::B })
        fail("A release disturbed the independently held B key");
}

void repeated_key_is_observable_without_becoming_another_press_edge()
{
    InputSystem input;
    input.advance_frame({ InputEvent::key_pressed(PhysicalKey::A) });
    input.advance_frame({ InputEvent::key_repeated(PhysicalKey::A) });

    InputFrame const& frame = input.frame();
    if (!frame.is_down(PhysicalKey::A) || frame.was_pressed(PhysicalKey::A) ||
        frame.was_released(PhysicalKey::A) || !frame.was_repeated(PhysicalKey::A))
    {
        fail("repeat changed the held key into a fresh legacy edge");
    }
    if (frame.ordered_events().size() != 1 ||
        frame.ordered_events()[0].type != InputEventType::KeyRepeated ||
        frame.ordered_events()[0].key != PhysicalKey::A)
    {
        fail("repeat was not retained as its own ordered diagnostic event");
    }
    if (frame.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::A })
        fail("repeat disturbed the held key set");
}

void num_lock_state_is_explicit_persistent_and_published_with_keyboard_state()
{
    InputSystem input;
    if (input.frame().num_lock_enabled())
        fail("neutral input started with NumLock enabled without an SDL modifier observation");

    input.begin_frame();
    input.apply_events({ InputEvent::key_pressed(PhysicalKey::A, true) });
    InputFrame const& enabled = input.frame();
    if (!enabled.num_lock_enabled() || !enabled.is_down(PhysicalKey::A) ||
        enabled.ordered_events().size() != 1 ||
        !enabled.ordered_events()[0].has_num_lock_state ||
        !enabled.ordered_events()[0].num_lock_enabled)
    {
        fail("NumLock was not present in callback-facing frame state when its key segment was published");
    }

    input.begin_frame();
    if (!input.frame().num_lock_enabled())
        fail("begin_frame cleared persistent NumLock state");
    input.apply_events({ InputEvent::key_repeated(PhysicalKey::A) });
    if (!input.frame().num_lock_enabled() || input.frame().ordered_events().size() != 1 ||
        input.frame().ordered_events()[0].has_num_lock_state)
    {
        fail("an event without an explicit modifier observation overwrote persistent NumLock state");
    }

    input.apply_events({ InputEvent::key_repeated(PhysicalKey::A, false) });
    if (input.frame().num_lock_enabled() || input.frame().ordered_events().size() != 2 ||
        !input.frame().ordered_events()[1].has_num_lock_state ||
        input.frame().ordered_events()[1].num_lock_enabled)
    {
        fail("a later explicit disabled NumLock observation was not published immediately");
    }

    input.advance_frame({ InputEvent::key_released(PhysicalKey::A, true) });
    input.advance_frame({ InputEvent::focus_lost() });
    if (!input.frame().num_lock_enabled() || input.frame().is_focused())
        fail("focus loss cleared persistent NumLock state");

    input.advance_frame({ InputEvent::key_pressed(PhysicalKey::B, false) });
    if (!input.frame().num_lock_enabled() || input.frame().ignored_events().size() != 1)
        fail("an unfocused modifier observation escaped the focus gate");

    input.advance_frame({
        InputEvent::focus_gained(),
        InputEvent::key_pressed(PhysicalKey::B, false),
    });
    if (input.frame().num_lock_enabled() || !input.frame().is_focused() ||
        !input.frame().is_down(PhysicalKey::B))
    {
        fail("a later focused modifier observation did not update persistent NumLock state");
    }
}

void focus_loss_releases_held_keys_in_legacy_order_and_focus_gain_stays_clean()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::key_pressed(PhysicalKey::B),
        InputEvent::key_pressed(PhysicalKey::A),
    });
    input.advance_frame({ InputEvent::focus_lost() });

    InputFrame const& lost = input.frame();
    if (lost.is_down(PhysicalKey::A) || lost.is_down(PhysicalKey::B) ||
        !lost.was_released(PhysicalKey::A) || !lost.was_released(PhysicalKey::B))
    {
        fail("focus loss did not release and clear every held key");
    }
    if (lost.ordered_events().size() != 2 ||
        lost.ordered_events()[0].type != InputEventType::KeyReleased ||
        lost.ordered_events()[0].key != PhysicalKey::A ||
        lost.ordered_events()[1].type != InputEventType::KeyReleased ||
        lost.ordered_events()[1].key != PhysicalKey::B)
    {
        fail("focus loss releases did not use ascending legacy identity order");
    }
    if (!lost.held_keys().empty())
        fail("focus loss retained held keys");

    input.advance_frame({ InputEvent::focus_gained() });
    InputFrame const& gained = input.frame();
    if (!gained.ordered_events().empty() || !gained.held_keys().empty() ||
        gained.was_pressed(PhysicalKey::A) || gained.was_released(PhysicalKey::A) ||
        gained.was_pressed(PhysicalKey::B) || gained.was_released(PhysicalKey::B))
    {
        fail("focus gain synthesized input instead of starting clean");
    }
}

void unknown_keys_are_inert_but_remain_diagnosable()
{
    InputSystem input;
    input.advance_frame({ InputEvent::key_pressed(PhysicalKey::A) });
    input.advance_frame({
        InputEvent::key_pressed(PhysicalKey::Unknown),
        InputEvent::key_released(PhysicalKey::Unknown),
        InputEvent::key_repeated(PhysicalKey::Unknown),
    });

    InputFrame const& frame = input.frame();
    if (!frame.is_down(PhysicalKey::A) || frame.was_pressed(PhysicalKey::A) ||
        frame.was_released(PhysicalKey::A) || frame.was_repeated(PhysicalKey::A))
    {
        fail("unknown input corrupted an independently held key");
    }
    if (!frame.ordered_events().empty() ||
        frame.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::A })
    {
        fail("unknown input leaked into stable legacy transitions or held state");
    }
    if (frame.ignored_events().size() != 3 ||
        frame.ignored_events()[0].type != InputEventType::KeyPressed ||
        frame.ignored_events()[1].type != InputEventType::KeyReleased ||
        frame.ignored_events()[2].type != InputEventType::KeyRepeated)
    {
        fail("unknown input was not retained as an ordered diagnostic");
    }
}

void representative_physical_keys_preserve_explicit_legacy_identities()
{
    struct Mapping
    {
        PhysicalKey key;
        LegacyKeyCode expected;
    };

    Mapping const mappings[] = {
        { PhysicalKey::Escape, 0x01 },
        { PhysicalKey::Digit1, 0x02 },
        { PhysicalKey::Digit2, 0x03 },
        { PhysicalKey::Digit3, 0x04 },
        { PhysicalKey::Digit4, 0x05 },
        { PhysicalKey::Digit5, 0x06 },
        { PhysicalKey::Digit6, 0x07 },
        { PhysicalKey::Digit7, 0x08 },
        { PhysicalKey::Digit8, 0x09 },
        { PhysicalKey::Digit9, 0x0a },
        { PhysicalKey::Digit0, 0x0b },
        { PhysicalKey::Minus, 0x0c },
        { PhysicalKey::Equals, 0x0d },
        { PhysicalKey::Backspace, 0x0e },
        { PhysicalKey::Tab, 0x0f },
        { PhysicalKey::Q, 0x10 },
        { PhysicalKey::W, 0x11 },
        { PhysicalKey::E, 0x12 },
        { PhysicalKey::R, 0x13 },
        { PhysicalKey::T, 0x14 },
        { PhysicalKey::Y, 0x15 },
        { PhysicalKey::U, 0x16 },
        { PhysicalKey::I, 0x17 },
        { PhysicalKey::O, 0x18 },
        { PhysicalKey::P, 0x19 },
        { PhysicalKey::LeftBracket, 0x1a },
        { PhysicalKey::RightBracket, 0x1b },
        { PhysicalKey::Enter, 0x1c },
        { PhysicalKey::LeftControl, 0x1d },
        { PhysicalKey::A, 0x1e },
        { PhysicalKey::S, 0x1f },
        { PhysicalKey::D, 0x20 },
        { PhysicalKey::F, 0x21 },
        { PhysicalKey::G, 0x22 },
        { PhysicalKey::H, 0x23 },
        { PhysicalKey::J, 0x24 },
        { PhysicalKey::K, 0x25 },
        { PhysicalKey::L, 0x26 },
        { PhysicalKey::Semicolon, 0x27 },
        { PhysicalKey::Apostrophe, 0x28 },
        { PhysicalKey::Grave, 0x29 },
        { PhysicalKey::LeftShift, 0x2a },
        { PhysicalKey::Backslash, 0x2b },
        { PhysicalKey::Z, 0x2c },
        { PhysicalKey::X, 0x2d },
        { PhysicalKey::C, 0x2e },
        { PhysicalKey::V, 0x2f },
        { PhysicalKey::B, 0x30 },
        { PhysicalKey::N, 0x31 },
        { PhysicalKey::M, 0x32 },
        { PhysicalKey::Comma, 0x33 },
        { PhysicalKey::Period, 0x34 },
        { PhysicalKey::Slash, 0x35 },
        { PhysicalKey::RightShift, 0x36 },
        { PhysicalKey::KeypadMultiply, 0x37 },
        { PhysicalKey::LeftAlt, 0x38 },
        { PhysicalKey::Space, 0x39 },
        { PhysicalKey::CapsLock, 0x3a },
        { PhysicalKey::F1, 0x3b },
        { PhysicalKey::F2, 0x3c },
        { PhysicalKey::F3, 0x3d },
        { PhysicalKey::F4, 0x3e },
        { PhysicalKey::F5, 0x3f },
        { PhysicalKey::F6, 0x40 },
        { PhysicalKey::F7, 0x41 },
        { PhysicalKey::F8, 0x42 },
        { PhysicalKey::F9, 0x43 },
        { PhysicalKey::F10, 0x44 },
        { PhysicalKey::NumLock, 0x45 },
        { PhysicalKey::ScrollLock, 0x46 },
        { PhysicalKey::Keypad7, 0x47 },
        { PhysicalKey::Keypad8, 0x48 },
        { PhysicalKey::Keypad9, 0x49 },
        { PhysicalKey::KeypadMinus, 0x4a },
        { PhysicalKey::Keypad4, 0x4b },
        { PhysicalKey::Keypad5, 0x4c },
        { PhysicalKey::Keypad6, 0x4d },
        { PhysicalKey::KeypadPlus, 0x4e },
        { PhysicalKey::Keypad1, 0x4f },
        { PhysicalKey::Keypad2, 0x50 },
        { PhysicalKey::Keypad3, 0x51 },
        { PhysicalKey::Keypad0, 0x52 },
        { PhysicalKey::KeypadPeriod, 0x53 },
        { PhysicalKey::NonUSBackslash, 0x56 },
        { PhysicalKey::F11, 0x57 },
        { PhysicalKey::F12, 0x58 },
        { PhysicalKey::F13, 0x64 },
        { PhysicalKey::F14, 0x65 },
        { PhysicalKey::F15, 0x66 },
        { PhysicalKey::KeypadEquals, 0x8d },
        { PhysicalKey::KeypadEnter, 0x9c },
        { PhysicalKey::RightControl, 0x9d },
        { PhysicalKey::KeypadComma, 0xb3 },
        { PhysicalKey::KeypadDivide, 0xb5 },
        { PhysicalKey::PrintScreen, 0xb7 },
        { PhysicalKey::RightAlt, 0xb8 },
        { PhysicalKey::Pause, 0xc5 },
        { PhysicalKey::Home, 0xc7 },
        { PhysicalKey::ArrowUp, 0xc8 },
        { PhysicalKey::PageUp, 0xc9 },
        { PhysicalKey::ArrowLeft, 0xcb },
        { PhysicalKey::ArrowRight, 0xcd },
        { PhysicalKey::End, 0xcf },
        { PhysicalKey::ArrowDown, 0xd0 },
        { PhysicalKey::PageDown, 0xd1 },
        { PhysicalKey::Insert, 0xd2 },
        { PhysicalKey::Delete, 0xd3 },
        { PhysicalKey::LeftSuper, 0xdb },
        { PhysicalKey::RightSuper, 0xdc },
        { PhysicalKey::Application, 0xdd },
        { PhysicalKey::Kana, 0x70 },
        { PhysicalKey::Convert, 0x79 },
        { PhysicalKey::NoConvert, 0x7b },
        { PhysicalKey::Yen, 0x7d },
    };

    bool seen_legacy_code[256] = {};
    for (Mapping const& mapping : mappings)
    {
        if (legacy_key_code(mapping.key) != mapping.expected)
            fail("supported physical key changed its explicit legacy identity");
        if (seen_legacy_code[mapping.expected])
            fail("two supported physical keys share an undocumented legacy identity");
        seen_legacy_code[mapping.expected] = true;
    }
    if ((sizeof(mappings) / sizeof(mappings[0])) !=
        static_cast<std::size_t>(PhysicalKey::Count) - 1)
    {
        fail("supported physical-key compatibility coverage is incomplete");
    }
    if (legacy_key_code(PhysicalKey::Unknown) != 0)
        fail("unknown physical key gained a legacy identity");
}

void non_seed_keys_use_generic_state_and_focus_release_order()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::key_pressed(PhysicalKey::F15),
        InputEvent::key_pressed(PhysicalKey::Digit1),
        InputEvent::key_repeated(PhysicalKey::F15),
    });
    InputFrame const& pressed = input.frame();
    if (!pressed.is_down(PhysicalKey::Digit1) || !pressed.is_down(PhysicalKey::F15) ||
        !pressed.was_pressed(PhysicalKey::Digit1) || !pressed.was_pressed(PhysicalKey::F15) ||
        !pressed.was_repeated(PhysicalKey::F15))
    {
        fail("generic physical-key state did not retain press/repeat semantics");
    }
    if (pressed.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::Digit1, PhysicalKey::F15 })
        fail("generic held keys did not use ascending legacy identity order");

    input.advance_frame({ InputEvent::focus_lost() });
    InputFrame const& lost = input.frame();
    if (lost.ordered_events().size() != 2 ||
        lost.ordered_events()[0].key != PhysicalKey::Digit1 ||
        lost.ordered_events()[1].key != PhysicalKey::F15 ||
        !lost.was_released(PhysicalKey::Digit1) || !lost.was_released(PhysicalKey::F15))
    {
        fail("generic focus loss did not release held keys in legacy identity order");
    }
}

void utf8_text_commit_and_composition_are_owned_ordered_and_separate_from_keys()
{
    InputSystem input;
    input.advance_frame({ InputEvent::key_pressed(PhysicalKey::A) });

    std::string const committed_text =
        "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd1\x96\xd1\x82 \xf0\x9f\x8c\x8d";
    std::string const composition_text = "\xd1\x81\xd0\xba\xd0\xbb\xd0\xb0\xd0\xb4";
    std::string long_text(80, 'x');
    InputEvent long_commit = InputEvent::text_committed(long_text);
    long_text.assign("mutated after event creation");
    input.advance_frame({
        InputEvent::text_committed(committed_text),
        InputEvent::text_composition(composition_text, 1, 3),
        long_commit,
        InputEvent::text_committed("repeat"),
        InputEvent::text_committed("repeat"),
    });

    InputFrame const& frame = input.frame();
    if (!frame.is_down(PhysicalKey::A) || frame.was_pressed(PhysicalKey::A) ||
        frame.was_released(PhysicalKey::A) || frame.was_repeated(PhysicalKey::A) ||
        frame.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::A })
    {
        fail("text input changed physical key state or frame edges");
    }

    std::vector<InputEvent> const& events = frame.ordered_events();
    if (events.size() != 5 ||
        events[0].type != InputEventType::TextCommitted ||
        events[0].text != "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd1\x96\xd1\x82 \xf0\x9f\x8c\x8d" ||
        events[1].type != InputEventType::TextComposition ||
        events[1].text != "\xd1\x81\xd0\xba\xd0\xbb\xd0\xb0\xd0\xb4" ||
        events[1].selection_start_codepoints != 1 || events[1].selection_length_codepoints != 3 ||
        events[2].type != InputEventType::TextCommitted || events[2].text != std::string(80, 'x') ||
        events[3].type != InputEventType::TextCommitted || events[3].text != "repeat" ||
        events[4].type != InputEventType::TextCommitted || events[4].text != "repeat")
    {
        fail("UTF-8 text events lost ownership, payload, range, order, or duplicates");
    }
}

void outer_frame_segments_preserve_edges_fifo_and_final_state()
{
    InputSystem input;
    input.begin_frame();
    input.apply_events({
        InputEvent::key_pressed(PhysicalKey::B),
        InputEvent::text_committed("first boundary"),
    });
    input.apply_events({
        InputEvent::key_pressed(PhysicalKey::A),
        InputEvent::key_released(PhysicalKey::B),
        InputEvent::text_composition("preedit", 2, 3),
    });
    input.apply_events({ InputEvent::key_repeated(PhysicalKey::A) });

    InputFrame const& frame = input.frame();
    if (!frame.was_pressed(PhysicalKey::A) || !frame.was_pressed(PhysicalKey::B) ||
        !frame.was_released(PhysicalKey::B) || !frame.was_repeated(PhysicalKey::A))
    {
        fail("a boundary reset an edge recorded earlier in the outer frame");
    }
    if (!frame.is_down(PhysicalKey::A) || frame.is_down(PhysicalKey::B) ||
        frame.held_keys() != std::vector<PhysicalKey>{ PhysicalKey::A })
    {
        fail("segmented application did not expose batch-final keyboard state");
    }
    auto const& events = frame.ordered_events();
    InputEventType const expected[] = {
        InputEventType::KeyPressed,
        InputEventType::TextCommitted,
        InputEventType::KeyPressed,
        InputEventType::KeyReleased,
        InputEventType::TextComposition,
        InputEventType::KeyRepeated,
    };
    if (events.size() != sizeof(expected) / sizeof(expected[0]))
        fail("segmented application changed the outer-frame event count");
    for (std::size_t index = 0; index < events.size(); ++index)
    {
        if (events[index].type != expected[index])
            fail("segmented application reordered an event across a boundary");
    }

    input.begin_frame();
    if (input.frame().was_pressed(PhysicalKey::A) || input.frame().was_pressed(PhysicalKey::B) ||
        input.frame().was_released(PhysicalKey::B) || input.frame().was_repeated(PhysicalKey::A) ||
        !input.frame().is_down(PhysicalKey::A))
    {
        fail("begin_frame did not clear edges exactly once while preserving held state");
    }
}

void focus_markers_release_once_and_gate_events_until_regained()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::key_pressed(PhysicalKey::B),
        InputEvent::key_pressed(PhysicalKey::A),
    });
    input.begin_frame();
    input.set_focus_gate(false);
    if (input.frame().is_focused())
        fail("the externally visible focus gate did not update immediately");
    input.apply_events({
        InputEvent::focus_lost(),
        InputEvent::key_pressed(PhysicalKey::C),
        InputEvent::text_committed("unfocused"),
        InputEvent::focus_lost(),
        InputEvent::focus_gained(),
        InputEvent::text_committed("regained"),
        InputEvent::key_pressed(PhysicalKey::D),
    });

    auto const& frame = input.frame();
    if (!frame.was_released(PhysicalKey::A) || !frame.was_released(PhysicalKey::B) ||
        frame.is_down(PhysicalKey::A) || frame.is_down(PhysicalKey::B))
    {
        fail("focus loss did not release all held keys");
    }
    if (frame.ordered_events().size() != 4 ||
        frame.ordered_events()[0].key != PhysicalKey::A ||
        frame.ordered_events()[1].key != PhysicalKey::B ||
        frame.ordered_events()[2].type != InputEventType::TextCommitted ||
        frame.ordered_events()[2].text != "regained" ||
        frame.ordered_events()[3].key != PhysicalKey::D)
    {
        fail("focus markers misrouted immediate text or changed release/input order");
    }
    if (frame.ignored_events().size() != 2 ||
        frame.ignored_events()[0].key != PhysicalKey::C ||
        frame.ignored_events()[1].text != "unfocused")
    {
        fail("unfocused key/text events were not quarantined in FIFO order");
    }
    if (!frame.is_focused() || !frame.is_down(PhysicalKey::D))
        fail("focus gain did not resume input at its stream marker");
}

void release_all_clears_keys_without_permanently_unfocusing_input()
{
    InputSystem input;
    input.advance_frame({ InputEvent::key_pressed(PhysicalKey::A) });
    input.begin_frame();
    input.apply_events({
        InputEvent::release_all(),
        InputEvent::release_all(),
        InputEvent::key_pressed(PhysicalKey::B),
    });

    auto const& frame = input.frame();
    if (!frame.is_focused() || frame.is_down(PhysicalKey::A) || !frame.is_down(PhysicalKey::B) ||
        !frame.was_released(PhysicalKey::A) || !frame.was_pressed(PhysicalKey::B))
    {
        fail("soft release-all changed focus or blocked subsequent input");
    }
    if (frame.ordered_events().size() != 2 ||
        frame.ordered_events()[0].type != InputEventType::KeyReleased ||
        frame.ordered_events()[0].key != PhysicalKey::A ||
        frame.ordered_events()[1].type != InputEventType::KeyPressed ||
        frame.ordered_events()[1].key != PhysicalKey::B)
    {
        fail("repeated release-all synthesized duplicate release callbacks");
    }
}

void discarded_event_records_preserve_state_without_replaying_events()
{
    InputSystem input;
    input.begin_frame();
    input.apply_events({
        InputEvent::key_pressed(PhysicalKey::A),
        InputEvent::text_committed("must not replay"),
        InputEvent::key_repeated(PhysicalKey::A),
    });
    input.discard_event_records();

    if (!input.frame().is_down(PhysicalKey::A) ||
        !input.frame().was_pressed(PhysicalKey::A) || !input.frame().was_repeated(PhysicalKey::A) ||
        !input.frame().ordered_events().empty() || !input.frame().ignored_events().empty())
    {
        fail("discard_event_records discarded state or retained event records");
    }

    input.begin_frame();
    input.apply_events({});
    if (!input.frame().is_down(PhysicalKey::A) ||
        input.frame().was_pressed(PhysicalKey::A) || input.frame().was_repeated(PhysicalKey::A) ||
        !input.frame().ordered_events().empty())
    {
        fail("discarded event records replayed in the following frame");
    }
    input.advance_frame({ InputEvent::key_released(PhysicalKey::A) });
    if (input.frame().is_down(PhysicalKey::A) || !input.frame().was_released(PhysicalKey::A))
        fail("a release after record discard did not match the retained held state");
}

void all_mouse_buttons_preserve_edges_and_held_state()
{
    InputSystem input;
    std::vector<InputEvent> presses;
    for (MouseButton button = 0; button < kMouseButtonCount; ++button)
        presses.push_back(InputEvent::mouse_button_pressed(button));
    input.advance_frame(presses);

    InputFrame const& pressed = input.frame();
    std::vector<MouseButton> expected_held;
    for (MouseButton button = 0; button < kMouseButtonCount; ++button)
    {
        expected_held.push_back(button);
        if (!pressed.is_mouse_button_down(button) ||
            !pressed.was_mouse_button_pressed(button) ||
            pressed.was_mouse_button_released(button))
        {
            fail("one of the eight mouse buttons lost its press/held state");
        }
    }
    if (pressed.held_mouse_buttons() != expected_held)
        fail("held mouse buttons did not use stable ascending button order");

    std::vector<InputEvent> releases;
    for (MouseButton button = 0; button < kMouseButtonCount; ++button)
        releases.push_back(InputEvent::mouse_button_released(button));
    input.advance_frame(releases);

    InputFrame const& released = input.frame();
    for (MouseButton button = 0; button < kMouseButtonCount; ++button)
    {
        if (released.is_mouse_button_down(button) ||
            released.was_mouse_button_pressed(button) ||
            !released.was_mouse_button_released(button))
        {
            fail("one of the eight mouse buttons lost its release state");
        }
    }
    if (!released.held_mouse_buttons().empty())
        fail("released mouse buttons remained held");
}

void mouse_motion_absolute_position_and_wheel_accumulate_and_reset_per_frame()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::mouse_motion(3, -2, 100.5f, 200.25f),
        InputEvent::mouse_motion(-1, 5, 110.0f, 220.0f),
        InputEvent::mouse_wheel(0.75f),
        InputEvent::mouse_wheel(0.50f),
        InputEvent::mouse_wheel(-2.50f),
    });

    InputFrame const& accumulated = input.frame();
    if (accumulated.mouse_relative_x() != 2 || accumulated.mouse_relative_y() != 3 ||
        !accumulated.has_mouse_absolute_position() || accumulated.mouse_absolute_x() != 110.0f ||
        accumulated.mouse_absolute_y() != 220.0f)
    {
        fail("mouse motion did not accumulate relative movement and retain the latest absolute position");
    }
    if (accumulated.mouse_wheel_delta() != -120 || accumulated.mouse_wheel_remainder() != -0.25f)
        fail("fractional mouse wheel input did not accumulate into exact legacy wheel steps");

    std::vector<InputEvent> const& events = accumulated.ordered_events();
    if (events.size() != 5 || events[0].type != InputEventType::MouseMotion ||
        events[1].type != InputEventType::MouseMotion ||
        events[2].type != InputEventType::MouseWheel || events[2].legacy_mouse_wheel_delta != 120 ||
        events[3].type != InputEventType::MouseWheel || events[3].legacy_mouse_wheel_delta != -120 ||
        events[4].type != InputEventType::MouseWheel || events[4].legacy_mouse_wheel_delta != -120)
    {
        fail("mouse motion/wheel events lost FIFO order or exact legacy wheel deltas");
    }

    input.begin_frame();
    InputFrame const& reset = input.frame();
    if (reset.mouse_relative_x() != 0 || reset.mouse_relative_y() != 0 ||
        reset.mouse_wheel_delta() != 0 || reset.mouse_wheel_remainder() != -0.25f ||
        !reset.has_mouse_absolute_position() || reset.mouse_absolute_x() != 110.0f ||
        reset.mouse_absolute_y() != 220.0f)
    {
        fail("frame start did not reset mouse deltas while preserving position and fractional wheel remainder");
    }

    input.apply_events({ InputEvent::mouse_wheel(-0.75f) });
    if (input.frame().mouse_wheel_delta() != -120 || input.frame().mouse_wheel_remainder() != 0.0f)
        fail("wheel remainder did not carry deterministically into the next frame");
}

void fractional_mouse_motion_preserves_raw_sign_and_clears_at_input_boundaries()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::mouse_motion(0.25f, -0.25f, 10.0f, 20.0f),
        InputEvent::mouse_motion(0.25f, -0.25f, 10.25f, 19.75f),
        InputEvent::mouse_motion(-0.125f, 0.125f, 10.125f, 19.875f),
    });

    InputFrame const& accumulated = input.frame();
    if (accumulated.mouse_relative_x() != 0.375f ||
        accumulated.mouse_relative_y() != -0.375f ||
        accumulated.mouse_absolute_x() != 10.125f ||
        accumulated.mouse_absolute_y() != 19.875f)
    {
        fail("fractional mouse motion was rounded or lost its raw sign in neutral frame state");
    }

    input.apply_events({ InputEvent::release_all() });
    if (input.frame().mouse_relative_x() != 0.0f || input.frame().mouse_relative_y() != 0.0f)
        fail("ReleaseAll did not clear fractional mouse frame state");

    input.apply_events({ InputEvent::mouse_motion(-0.5f, 0.5f, 9.625f, 20.375f) });
    if (input.frame().mouse_relative_x() != -0.5f || input.frame().mouse_relative_y() != 0.5f)
        fail("mouse motion did not resume with exact signed fractions after ReleaseAll");

    input.apply_events({ InputEvent::focus_lost() });
    if (input.frame().mouse_relative_x() != 0.0f || input.frame().mouse_relative_y() != 0.0f)
        fail("focus loss did not clear fractional mouse frame state");
}

void focus_loss_releases_mouse_buttons_clears_transients_and_gates_mouse_input()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::mouse_button_pressed(7),
        InputEvent::mouse_button_pressed(0),
        InputEvent::mouse_motion(4, -6, 10.0f, 20.0f),
        InputEvent::mouse_wheel(0.5f),
    });
    input.begin_frame();
    input.apply_events({
        InputEvent::focus_lost(),
        InputEvent::mouse_button_pressed(3),
        InputEvent::mouse_motion(9, 8, 30.0f, 40.0f),
        InputEvent::mouse_wheel(1.0f),
    });

    InputFrame const& lost = input.frame();
    if (lost.is_focused() || lost.is_mouse_button_down(0) || lost.is_mouse_button_down(7) ||
        !lost.was_mouse_button_released(0) || !lost.was_mouse_button_released(7) ||
        !lost.held_mouse_buttons().empty())
    {
        fail("focus loss did not synthesize and retain releases for held mouse buttons");
    }
    if (lost.mouse_relative_x() != 0 || lost.mouse_relative_y() != 0 ||
        lost.mouse_wheel_delta() != 0 || lost.mouse_wheel_remainder() != 0.0f)
    {
        fail("focus loss did not clear mouse movement and wheel transients");
    }
    if (lost.ordered_events().size() != 2 ||
        lost.ordered_events()[0].type != InputEventType::MouseButtonReleased ||
        lost.ordered_events()[0].mouse_button != 0 ||
        lost.ordered_events()[1].type != InputEventType::MouseButtonReleased ||
        lost.ordered_events()[1].mouse_button != 7)
    {
        fail("focus loss did not synthesize mouse releases in stable button order");
    }
    if (lost.ignored_events().size() != 3 ||
        lost.ignored_events()[0].type != InputEventType::MouseButtonPressed ||
        lost.ignored_events()[1].type != InputEventType::MouseMotion ||
        lost.ignored_events()[2].type != InputEventType::MouseWheel)
    {
        fail("unfocused mouse input was not gated and retained for diagnosis in FIFO order");
    }

    input.begin_frame();
    input.apply_events({
        InputEvent::focus_gained(),
        InputEvent::mouse_button_pressed(3),
        InputEvent::mouse_motion(1, 2, 31.0f, 42.0f),
    });
    if (!input.frame().is_focused() || !input.frame().is_mouse_button_down(3) ||
        input.frame().mouse_relative_x() != 1 || input.frame().mouse_relative_y() != 2)
    {
        fail("focus gain did not resume mouse input at its stream marker");
    }
}

void empty_composition_is_an_ordered_cancellation_not_a_commit()
{
    InputSystem input;
    input.advance_frame({
        InputEvent::text_composition("candidate", 1, 4),
        InputEvent::text_composition("", 0, 0),
    });
    auto const& events = input.frame().ordered_events();
    if (events.size() != 2 || events[0].type != InputEventType::TextComposition ||
        events[1].type != InputEventType::TextComposition || !events[1].text.empty() ||
        events[1].selection_start_codepoints != 0 || events[1].selection_length_codepoints != 0)
    {
        fail("composition cancellation was dropped or changed into committed text");
    }
}

void cp1251_conversion_accepts_complete_commits_atomically()
{
    std::string output = "sentinel";
    if (!utf8_to_cp1251("ASCII", output) || output != "ASCII")
        fail("ASCII UTF-8 commit did not convert to CP1251");

    std::string const cyrillic_utf8 =
        "\xd0\x90\xd0\x91\xd0\x92\xd0\x81\xd0\xb0\xd0\xb1\xd0\xb2\xd1\x91";
    std::string const cyrillic_cp1251 =
        "\xc0\xc1\xc2\xa8\xe0\xe1\xe2\xb8";
    if (!utf8_to_cp1251(cyrillic_utf8, output) || output != cyrillic_cp1251)
        fail("representable Cyrillic UTF-8 did not preserve its CP1251 bytes");

    if (!utf8_to_cp1251("\xe2\x82\xac", output) ||
        output != std::string(1, static_cast<char>(0x88)))
    {
        fail("representable Euro sign did not convert to its CP1251 byte");
    }

    std::string const long_commit(256, 'x');
    if (!utf8_to_cp1251(long_commit, output) || output != long_commit)
        fail("a commit larger than the old 64-byte transport buffer was truncated");
}

void cp1251_conversion_rejects_invalid_or_unrepresentable_commits_atomically()
{
    struct InvalidCommit
    {
        std::string bytes;
        char const* description;
    };
    InvalidCommit const invalid[] = {
        { std::string("A\0B", 3), "embedded NUL" },
        { std::string("\x80", 1), "lone continuation byte" },
        { std::string("\xc2", 1), "truncated two-byte sequence" },
        { std::string("\xe2\x82", 2), "truncated three-byte sequence" },
        { std::string("\xf0\x9f\x8c", 3), "truncated four-byte sequence" },
        { std::string("\xc0\xaf", 2), "overlong UTF-8" },
        { std::string("\xe2\x28\xa1", 3), "invalid continuation" },
        { std::string("\xed\xa0\x80", 3), "UTF-8 surrogate" },
        { std::string("\xf4\x90\x80\x80", 4), "out-of-range codepoint" },
        { std::string("\xf0\x9f\x8c\x8d", 4), "unrepresentable emoji" },
        { std::string("ok\xe2\x82\xac\xf0\x9f\x8c\x8d", 9), "valid prefix then invalid suffix" },
    };
    for (InvalidCommit const& commit : invalid)
    {
        std::string output = "unchanged";
        if (utf8_to_cp1251(commit.bytes, output))
            fail(commit.description);
        if (output != "unchanged")
            fail("failed conversion partially changed the caller's output");
    }

    std::string output = "nonempty";
    if (!utf8_to_cp1251("", output) || !output.empty())
        fail("empty committed text did not atomically replace output with empty text");
}
} // namespace

int main()
{
    legacy_async_key_codes_classify_keyboard_mouse_and_unknown_ranges();
    physical_key_press_preserves_legacy_identity_and_frame_edges();
    simultaneous_edges_keep_arrival_order_while_held_keys_use_legacy_order();
    repeated_key_is_observable_without_becoming_another_press_edge();
    num_lock_state_is_explicit_persistent_and_published_with_keyboard_state();
    focus_loss_releases_held_keys_in_legacy_order_and_focus_gain_stays_clean();
    unknown_keys_are_inert_but_remain_diagnosable();
    representative_physical_keys_preserve_explicit_legacy_identities();
    non_seed_keys_use_generic_state_and_focus_release_order();
    utf8_text_commit_and_composition_are_owned_ordered_and_separate_from_keys();
    outer_frame_segments_preserve_edges_fifo_and_final_state();
    focus_markers_release_once_and_gate_events_until_regained();
    release_all_clears_keys_without_permanently_unfocusing_input();
    discarded_event_records_preserve_state_without_replaying_events();
    all_mouse_buttons_preserve_edges_and_held_state();
    mouse_motion_absolute_position_and_wheel_accumulate_and_reset_per_frame();
    fractional_mouse_motion_preserves_raw_sign_and_clears_at_input_boundaries();
    focus_loss_releases_mouse_buttons_clears_transients_and_gates_mouse_input();
    empty_composition_is_an_ordered_cancellation_not_a_commit();
    cp1251_conversion_accepts_complete_commits_atomically();
    cp1251_conversion_rejects_invalid_or_unrepresentable_commits_atomically();
    return EXIT_SUCCESS;
}
