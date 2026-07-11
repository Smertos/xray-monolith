#include "InputSystem.h"

#include <algorithm>

namespace xray
{
namespace input
{
namespace
{
PhysicalKey physical_key_from_legacy_code(LegacyKeyCode code)
{
    for (std::uint16_t value = 1; value < static_cast<std::uint16_t>(PhysicalKey::Count); ++value)
    {
        PhysicalKey const key = static_cast<PhysicalKey>(value);
        if (legacy_key_code(key) == code)
            return key;
    }
    return PhysicalKey::Unknown;
}

std::size_t state_index(PhysicalKey key)
{
    return static_cast<std::size_t>(legacy_key_code(key));
}
} // namespace

bool InputFrame::is_down(PhysicalKey key) const
{
    LegacyKeyCode const code = legacy_key_code(key);
    return code != 0 && m_down[state_index(key)];
}

bool InputFrame::was_pressed(PhysicalKey key) const
{
    LegacyKeyCode const code = legacy_key_code(key);
    return code != 0 && m_pressed[state_index(key)];
}

bool InputFrame::was_released(PhysicalKey key) const
{
    LegacyKeyCode const code = legacy_key_code(key);
    return code != 0 && m_released[state_index(key)];
}

bool InputFrame::was_repeated(PhysicalKey key) const
{
    LegacyKeyCode const code = legacy_key_code(key);
    return code != 0 && m_repeated[state_index(key)];
}

bool InputFrame::is_focused() const
{
    return m_focused;
}

std::vector<InputEvent> const& InputFrame::ordered_events() const
{
    return m_ordered_events;
}

std::vector<InputEvent> const& InputFrame::ignored_events() const
{
    return m_ignored_events;
}

std::vector<PhysicalKey> const& InputFrame::held_keys() const
{
    return m_held_keys;
}

void InputSystem::begin_frame()
{
    m_frame.m_pressed.fill(false);
    m_frame.m_released.fill(false);
    m_frame.m_repeated.fill(false);
    m_frame.m_ordered_events.clear();
    m_frame.m_ignored_events.clear();
}

void InputSystem::apply_events(std::vector<InputEvent> const& events)
{

    for (InputEvent const& event : events)
    {
        if (event.type == InputEventType::FocusLost || event.type == InputEventType::ReleaseAll)
        {
            for (LegacyKeyCode code = 1; code < m_frame.m_down.size(); ++code)
            {
                if (!m_frame.m_down[code])
                    continue;

                PhysicalKey const key = physical_key_from_legacy_code(code);
                m_frame.m_down[code] = false;
                m_frame.m_released[code] = true;
                m_frame.m_ordered_events.push_back(InputEvent::key_released(key));
            }
            if (event.type == InputEventType::FocusLost)
            {
                m_event_stream_focused = false;
                m_frame.m_focused = false;
            }
            continue;
        }
        if (event.type == InputEventType::FocusGained)
        {
            m_event_stream_focused = true;
            m_frame.m_focused = true;
            continue;
        }
        if (!m_event_stream_focused)
        {
            m_frame.m_ignored_events.push_back(event);
            continue;
        }
        if (event.type == InputEventType::TextCommitted || event.type == InputEventType::TextComposition)
        {
            m_frame.m_ordered_events.push_back(event);
            continue;
        }
        LegacyKeyCode const code = legacy_key_code(event.key);
        if (code == 0)
        {
            m_frame.m_ignored_events.push_back(event);
            continue;
        }

        if (event.type == InputEventType::KeyPressed)
        {
            m_frame.m_down[code] = true;
            m_frame.m_pressed[code] = true;
        }
        else if (event.type == InputEventType::KeyReleased)
        {
            m_frame.m_down[code] = false;
            m_frame.m_released[code] = true;
        }
        else
        {
            m_frame.m_repeated[code] = true;
        }
        m_frame.m_ordered_events.push_back(event);
    }

    m_frame.m_held_keys.clear();

    for (LegacyKeyCode code = 1; code < m_frame.m_down.size(); ++code)
    {
        if (m_frame.m_down[code])
            m_frame.m_held_keys.push_back(physical_key_from_legacy_code(code));
    }
}

void InputSystem::advance_frame(std::vector<InputEvent> const& events)
{
    begin_frame();
    apply_events(events);
}

void InputSystem::set_focus_gate(bool focused)
{
    m_frame.m_focused = focused;
}

void InputSystem::discard_event_records()
{
    m_frame.m_ordered_events.clear();
    m_frame.m_ignored_events.clear();
}

InputFrame const& InputSystem::frame() const
{
    return m_frame;
}
} // namespace input
} // namespace xray
