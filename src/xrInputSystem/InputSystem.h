#pragma once

#include "../xrInputContract/InputEvent.h"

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
    std::vector<InputEvent> const& ordered_events() const;
    std::vector<InputEvent> const& ignored_events() const;
    std::vector<PhysicalKey> const& held_keys() const;

private:
    std::array<bool, 256> m_down = {};
    std::array<bool, 256> m_pressed = {};
    std::array<bool, 256> m_released = {};
    std::array<bool, 256> m_repeated = {};
    bool m_focused = true;
    std::vector<InputEvent> m_ordered_events;
    std::vector<InputEvent> m_ignored_events;
    std::vector<PhysicalKey> m_held_keys;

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
    InputFrame const& frame() const;

private:
    InputFrame m_frame;
    bool m_event_stream_focused = true;
};
} // namespace input
} // namespace xray
