#pragma once

#ifndef XR_MODULES
#include "../xrInputContract/InputEvent.h"
#endif

#include <array>
#include <vector>

namespace xray
{
namespace input
{
class InputFrame
{
public:
    bool is_down(PhysicalKey key) const;
    bool was_pressed(PhysicalKey key) const;
    bool was_released(PhysicalKey key) const;
    bool was_repeated(PhysicalKey key) const;
    bool is_focused() const;
    bool num_lock_enabled() const;
    std::vector<InputEvent> const& ordered_events() const;
    std::vector<InputEvent> const& ignored_events() const;
    std::vector<PhysicalKey> const& held_keys() const;
    bool is_mouse_button_down(MouseButton button) const;
    bool was_mouse_button_pressed(MouseButton button) const;
    bool was_mouse_button_released(MouseButton button) const;
    std::vector<MouseButton> const& held_mouse_buttons() const;
    float mouse_relative_x() const;
    float mouse_relative_y() const;
    bool has_mouse_absolute_position() const;
    float mouse_absolute_x() const;
    float mouse_absolute_y() const;
    std::int32_t mouse_wheel_delta() const;
    float mouse_wheel_remainder() const;

private:
    std::array<bool, 256> m_down = {};
    std::array<bool, 256> m_pressed = {};
    std::array<bool, 256> m_released = {};
    std::array<bool, 256> m_repeated = {};
    bool m_focused = true;
    bool m_num_lock_enabled = false;
    std::vector<InputEvent> m_ordered_events;
    std::vector<InputEvent> m_ignored_events;
    std::vector<PhysicalKey> m_held_keys;
    std::array<bool, kMouseButtonCount> m_mouse_down = {};
    std::array<bool, kMouseButtonCount> m_mouse_pressed = {};
    std::array<bool, kMouseButtonCount> m_mouse_released = {};
    std::vector<MouseButton> m_held_mouse_buttons;
    float m_mouse_relative_x = 0.0f;
    float m_mouse_relative_y = 0.0f;
    bool m_has_mouse_absolute_position = false;
    float m_mouse_absolute_x = 0.0f;
    float m_mouse_absolute_y = 0.0f;
    std::int32_t m_mouse_wheel_delta = 0;
    float m_mouse_wheel_remainder = 0.0f;

    friend class InputSystem;
};

class InputSystem
{
public:
    // One outer engine frame may contain several FIFO event segments separated
    // by platform events. Clear edge state once, then apply every segment.
    void begin_frame();
    void apply_events(std::vector<InputEvent> const& events);
    void advance_frame(std::vector<InputEvent> const& events);
    // Update the externally visible gate immediately without reordering
    // already queued events; the event stream catches up at its focus marker.
    void set_focus_gate(bool focused);
    void discard_event_records();
    void clear_mouse_transients();
    InputFrame const& frame() const;

private:
    InputFrame m_frame;
    bool m_event_stream_focused = true;
};
} // namespace input
} // namespace xray
