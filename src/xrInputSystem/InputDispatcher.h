#pragma once

#include "InputSystem.h"

#include <cstdint>
#include <string>
#include <vector>

namespace xray
{
namespace input
{
using InputSegmentCompletion = std::uint64_t;
inline constexpr InputSegmentCompletion kNoInputSegmentCompletion = 0;

struct InputDispatchCallbacks
{
    void (*publish_keyboard_state)(void* context, InputFrame const& frame) = nullptr;
    void (*dispatch_key_pressed)(void* context, LegacyKeyCode key) = nullptr;
    void (*dispatch_key_released)(void* context, LegacyKeyCode key) = nullptr;
    void (*dispatch_key_repeated)(void* context, LegacyKeyCode key) = nullptr;
    void (*dispatch_key_held)(void* context, LegacyKeyCode key) = nullptr;
    void (*dispatch_text_committed)(void* context, std::string const& text) = nullptr;
    void (*dispatch_text_composition)(void* context, std::string const& text,
        std::int32_t selection_start_codepoints, std::int32_t selection_length_codepoints) = nullptr;
    void (*report_ignored_text_input)(void* context) = nullptr;
    void (*segment_completed)(void* context, InputSegmentCompletion completion) = nullptr;
    bool (*wants_text_input)(void* context) = nullptr;
    // Mouse callbacks are appended so existing positional keyboard/text hosts
    // remain source-compatible while they migrate to the neutral mouse path.
    void (*dispatch_mouse_pressed)(void* context, MouseButton button) = nullptr;
    void (*dispatch_mouse_released)(void* context, MouseButton button) = nullptr;
    void (*dispatch_mouse_held)(void* context, MouseButton button) = nullptr;
    void (*dispatch_mouse_moved)(void* context, std::int32_t x, std::int32_t y) = nullptr;
    void (*dispatch_mouse_wheel)(void* context, std::int32_t delta) = nullptr;
    void (*dispatch_mouse_stopped)(void* context, MouseAxis axis) = nullptr;
    std::uint64_t (*monotonic_time_ms)(void* context) = nullptr;
};

struct InputDispatchHost
{
    void* context = nullptr;
    InputDispatchCallbacks const* callbacks = nullptr;
};

class InputDispatcher
{
public:
    void begin_frame(bool delivery_enabled);
    void push(InputEvent event, InputSegmentCompletion completion = kNoInputSegmentCompletion);
    void boundary();
    void flush(InputDispatchHost& host);
    void end_frame(InputDispatchHost& host);
    void receiver_transition();
    bool wants_text_input(InputDispatchHost const& host) const;
    bool frame_open() const;
    InputFrame const& frame() const;

private:
    struct Segment
    {
        std::vector<InputEvent> events;
        InputSegmentCompletion completion = kNoInputSegmentCompletion;
    };

    void seal_open_segment();
    void dispatch_ordered_event(InputDispatchHost& host, InputEvent const& event);

    InputSystem m_input;
    std::vector<InputEvent> m_open_segment;
    std::vector<Segment> m_sealed_segments;
    bool m_frame_open = false;
    bool m_flushing = false;
    bool m_delivery_enabled = true;
    std::array<bool, kMouseButtonCount> m_frame_start_mouse_buttons = {};
    std::array<bool, 2> m_mouse_axis_stop_pending = {};
    std::array<std::uint64_t, 2> m_mouse_axis_last_motion_ms = {};
};
} // namespace input
} // namespace xray
