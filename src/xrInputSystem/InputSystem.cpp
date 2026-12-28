#ifdef XR_MODULES
#include "xrPrelude.h"
import std.compat;
import xr.inputsystem.pure;
#endif
#ifndef XR_MODULES
#include "InputSystem.h"
#endif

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

bool InputFrame::num_lock_enabled() const
{
    return m_num_lock_enabled;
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

bool InputFrame::is_mouse_button_down(MouseButton button) const
{
    return button < kMouseButtonCount && m_mouse_down[button];
}

bool InputFrame::was_mouse_button_pressed(MouseButton button) const
{
    return button < kMouseButtonCount && m_mouse_pressed[button];
}

bool InputFrame::was_mouse_button_released(MouseButton button) const
{
    return button < kMouseButtonCount && m_mouse_released[button];
}

std::vector<MouseButton> const& InputFrame::held_mouse_buttons() const { return m_held_mouse_buttons; }
float InputFrame::mouse_relative_x() const { return m_mouse_relative_x; }
float InputFrame::mouse_relative_y() const { return m_mouse_relative_y; }
bool InputFrame::has_mouse_absolute_position() const { return m_has_mouse_absolute_position; }
float InputFrame::mouse_absolute_x() const { return m_mouse_absolute_x; }
float InputFrame::mouse_absolute_y() const { return m_mouse_absolute_y; }
std::int32_t InputFrame::mouse_wheel_delta() const { return m_mouse_wheel_delta; }
float InputFrame::mouse_wheel_remainder() const { return m_mouse_wheel_remainder; }

void InputSystem::begin_frame()
{
    m_frame.m_pressed.fill(false);
    m_frame.m_released.fill(false);
    m_frame.m_repeated.fill(false);
    m_frame.m_mouse_pressed.fill(false);
    m_frame.m_mouse_released.fill(false);
    m_frame.m_mouse_relative_x = 0.0f;
    m_frame.m_mouse_relative_y = 0.0f;
    m_frame.m_mouse_wheel_delta = 0;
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
            for (MouseButton button = 0; button < kMouseButtonCount; ++button)
            {
                if (!m_frame.m_mouse_down[button])
                    continue;
                m_frame.m_mouse_down[button] = false;
                m_frame.m_mouse_released[button] = true;
                m_frame.m_ordered_events.push_back(InputEvent::mouse_button_released(button));
            }
            clear_mouse_transients();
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
        if (event.type == InputEventType::MouseButtonPressed || event.type == InputEventType::MouseButtonReleased)
        {
            if (event.mouse_button >= kMouseButtonCount)
            {
                m_frame.m_ignored_events.push_back(event);
                continue;
            }
            bool const pressed = event.type == InputEventType::MouseButtonPressed;
            m_frame.m_mouse_down[event.mouse_button] = pressed;
            m_frame.m_mouse_pressed[event.mouse_button] |= pressed;
            m_frame.m_mouse_released[event.mouse_button] |= !pressed;
            m_frame.m_ordered_events.push_back(event);
            continue;
        }
        if (event.type == InputEventType::MouseMotion)
        {
            m_frame.m_mouse_relative_x += event.mouse_relative_x;
            m_frame.m_mouse_relative_y += event.mouse_relative_y;
            m_frame.m_has_mouse_absolute_position = true;
            m_frame.m_mouse_absolute_x = event.mouse_absolute_x;
            m_frame.m_mouse_absolute_y = event.mouse_absolute_y;
            m_frame.m_ordered_events.push_back(event);
            continue;
        }
        if (event.type == InputEventType::MouseWheel)
        {
            m_frame.m_mouse_wheel_remainder += event.mouse_wheel_y;
            while (m_frame.m_mouse_wheel_remainder >= 1.0f)
            {
                InputEvent step = event;
                step.legacy_mouse_wheel_delta = 120;
                m_frame.m_ordered_events.push_back(step);
                m_frame.m_mouse_wheel_delta += 120;
                m_frame.m_mouse_wheel_remainder -= 1.0f;
            }
            while (m_frame.m_mouse_wheel_remainder <= -1.0f)
            {
                InputEvent step = event;
                step.legacy_mouse_wheel_delta = -120;
                m_frame.m_ordered_events.push_back(step);
                m_frame.m_mouse_wheel_delta -= 120;
                m_frame.m_mouse_wheel_remainder += 1.0f;
            }
            continue;
        }
        if (event.has_num_lock_state)
            m_frame.m_num_lock_enabled = event.num_lock_enabled;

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
    m_frame.m_held_mouse_buttons.clear();

    for (LegacyKeyCode code = 1; code < m_frame.m_down.size(); ++code)
    {
        if (m_frame.m_down[code])
            m_frame.m_held_keys.push_back(physical_key_from_legacy_code(code));
    }
    for (MouseButton button = 0; button < kMouseButtonCount; ++button)
    {
        if (m_frame.m_mouse_down[button])
            m_frame.m_held_mouse_buttons.push_back(button);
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

void InputSystem::clear_mouse_transients()
{
    m_frame.m_mouse_relative_x = 0.0f;
    m_frame.m_mouse_relative_y = 0.0f;
    m_frame.m_mouse_wheel_delta = 0;
    m_frame.m_mouse_wheel_remainder = 0.0f;
}

InputFrame const& InputSystem::frame() const
{
    return m_frame;
}
} // namespace input
} // namespace xray
