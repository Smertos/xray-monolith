#ifdef XR_MODULES
#include <math.h>
#include "xrPrelude.h"
import std.compat;
import xr.inputsystem.pure;
#endif
#ifndef XR_MODULES
#include "InputDispatcher.h"
#endif

#include <cassert>
#include <cmath>
#include <limits>
#include <utility>

namespace xray
{
namespace input
{
namespace
{
bool joins_open_segment(InputEventType type)
{
    return type == InputEventType::KeyPressed || type == InputEventType::KeyReleased ||
        type == InputEventType::KeyRepeated || type == InputEventType::MouseButtonPressed ||
        type == InputEventType::MouseButtonReleased || type == InputEventType::MouseMotion ||
        type == InputEventType::MouseWheel;
}

std::int32_t consume_whole_mouse_delta(double& accumulated)
{
    double constexpr minimum = std::numeric_limits<std::int32_t>::min();
    double constexpr maximum = std::numeric_limits<std::int32_t>::max();
    if (accumulated <= minimum)
    {
        accumulated -= minimum;
        return std::numeric_limits<std::int32_t>::min();
    }
    if (accumulated >= maximum)
    {
        accumulated -= maximum;
        return std::numeric_limits<std::int32_t>::max();
    }
    std::int32_t const whole = static_cast<std::int32_t>(std::trunc(accumulated));
    accumulated -= whole;
    return whole;
}
} // namespace

void InputDispatcher::begin_frame(bool delivery_enabled)
{
    assert(!m_frame_open);
    m_input.begin_frame();
    for (MouseButton button = 0; button < kMouseButtonCount; ++button)
        m_frame_start_mouse_buttons[button] = m_input.frame().is_mouse_button_down(button);
    m_delivery_enabled = delivery_enabled;
    m_frame_open = true;
}

void InputDispatcher::push(InputEvent event, InputSegmentCompletion completion)
{
    assert(m_frame_open);
    if (joins_open_segment(event.type))
    {
        assert(completion == kNoInputSegmentCompletion);
        m_open_segment.push_back(std::move(event));
        return;
    }

    seal_open_segment();
    Segment segment;
    segment.events.push_back(std::move(event));
    segment.completion = completion;
    m_sealed_segments.push_back(std::move(segment));
}

void InputDispatcher::boundary()
{
    assert(m_frame_open);
    seal_open_segment();
}

void InputDispatcher::seal_open_segment()
{
    if (m_open_segment.empty())
        return;
    Segment segment;
    segment.events = std::move(m_open_segment);
    m_sealed_segments.push_back(std::move(segment));
    m_open_segment.clear();
}

void InputDispatcher::flush(InputDispatchHost& host)
{
    assert(m_frame_open);
    seal_open_segment();
    if (m_flushing)
        return;

    m_flushing = true;
    while (!m_sealed_segments.empty())
    {
        std::vector<Segment> segments;
        segments.swap(m_sealed_segments);
        for (Segment const& segment : segments)
        {
            std::size_t const ordered_begin = m_input.frame().ordered_events().size();
            std::size_t const ignored_begin = m_input.frame().ignored_events().size();
            m_input.apply_events(segment.events);

            for (InputEvent const& event : segment.events)
            {
                if (event.type == InputEventType::FocusLost || event.type == InputEventType::ReleaseAll)
                {
                    m_mouse_axis_stop_pending.fill(false);
                    m_mouse_axis_fractional_remainder.fill(0.0);
                    break;
                }
            }

            // Legacy callbacks query CInput synchronously, so publish the
            // complete segment state before the first callback.
            host.callbacks->publish_input_state(host.context, m_input.frame());

            if (m_delivery_enabled)
            {
                std::size_t const ignored_end = m_input.frame().ignored_events().size();
                for (std::size_t index = ignored_begin; index < ignored_end; ++index)
                {
                    InputEventType const type = m_input.frame().ignored_events()[index].type;
                    if (type == InputEventType::TextCommitted || type == InputEventType::TextComposition)
                        host.callbacks->report_ignored_text_input(host.context);
                }

                std::size_t const ordered_end = m_input.frame().ordered_events().size();
                for (std::size_t index = ordered_begin; index < ordered_end; ++index)
                {
                    // Callbacks can seal more dispatcher work. Keep no reference
                    // into InputFrame storage alive across that callback.
                    InputEvent const event = m_input.frame().ordered_events()[index];
                    dispatch_ordered_event(host, event);
                }
            }

            if (segment.completion != kNoInputSegmentCompletion)
                host.callbacks->segment_completed(host.context, segment.completion);
        }
    }
    m_flushing = false;

    if (!m_delivery_enabled)
        m_input.discard_event_records();
}

void InputDispatcher::dispatch_ordered_event(InputDispatchHost& host, InputEvent const& event)
{
    LegacyKeyCode const key = legacy_key_code(event.key);
    switch (event.type)
    {
    case InputEventType::KeyPressed:
        host.callbacks->dispatch_key_pressed(host.context, key);
        break;
    case InputEventType::KeyReleased:
        host.callbacks->dispatch_key_released(host.context, key);
        break;
    case InputEventType::KeyRepeated:
        host.callbacks->dispatch_key_repeated(host.context, key);
        break;
    case InputEventType::MouseButtonPressed:
        if (host.callbacks->dispatch_mouse_pressed)
            host.callbacks->dispatch_mouse_pressed(host.context, event.mouse_button);
        break;
    case InputEventType::MouseButtonReleased:
        if (host.callbacks->dispatch_mouse_released)
            host.callbacks->dispatch_mouse_released(host.context, event.mouse_button);
        break;
    case InputEventType::MouseMotion:
    {
        std::uint64_t now = 0;
        if ((event.mouse_relative_x != 0.0f || event.mouse_relative_y != 0.0f) &&
            host.callbacks->monotonic_time_ms)
            now = host.callbacks->monotonic_time_ms(host.context);
        if (event.mouse_relative_x != 0.0f && host.callbacks->monotonic_time_ms)
        {
            m_mouse_axis_stop_pending[0] = true;
            m_mouse_axis_last_motion_ms[0] = now;
        }
        if (event.mouse_relative_y != 0.0f && host.callbacks->monotonic_time_ms)
        {
            m_mouse_axis_stop_pending[1] = true;
            m_mouse_axis_last_motion_ms[1] = now;
        }
        m_mouse_axis_fractional_remainder[0] += event.mouse_relative_x;
        m_mouse_axis_fractional_remainder[1] += event.mouse_relative_y;
        std::int32_t const x = consume_whole_mouse_delta(m_mouse_axis_fractional_remainder[0]);
        std::int32_t const y = consume_whole_mouse_delta(m_mouse_axis_fractional_remainder[1]);
        if ((x != 0 || y != 0) && host.callbacks->dispatch_mouse_moved)
            host.callbacks->dispatch_mouse_moved(host.context, x, y);
        break;
    }
    case InputEventType::MouseWheel:
        if (event.legacy_mouse_wheel_delta != 0 && host.callbacks->dispatch_mouse_wheel)
            host.callbacks->dispatch_mouse_wheel(host.context, event.legacy_mouse_wheel_delta);
        break;
    case InputEventType::TextCommitted:
        host.callbacks->dispatch_text_committed(host.context, event.text);
        break;
    case InputEventType::TextComposition:
        host.callbacks->dispatch_text_composition(
            host.context, event.text, event.selection_start_codepoints, event.selection_length_codepoints);
        break;
    default:
        break;
    }
}

void InputDispatcher::end_frame(InputDispatchHost& host)
{
    if (!m_frame_open)
        return;

    // This seals only work that was open on entry. An event pushed without a
    // boundary by a callback during this flush remains attributed to the next
    // explicit boundary, after this frame's hold callbacks.
    flush(host);
    if (m_delivery_enabled)
    {
        std::vector<PhysicalKey> const held_keys = m_input.frame().held_keys();
        for (PhysicalKey key : held_keys)
        {
            // A hold callback may synchronously flush FocusLost/ReleaseAll.
            // Revalidate state before every remaining hold.
            if (m_input.frame().is_down(key))
                host.callbacks->dispatch_key_held(host.context, legacy_key_code(key));
        }
        for (MouseButton button = 0; button < kMouseButtonCount; ++button)
        {
            if (m_frame_start_mouse_buttons[button] && m_input.frame().is_mouse_button_down(button) &&
                host.callbacks->dispatch_mouse_held)
                host.callbacks->dispatch_mouse_held(host.context, button);
        }

        if (m_mouse_axis_stop_pending[0] || m_mouse_axis_stop_pending[1])
        {
            for (std::size_t axis = 0; axis < m_mouse_axis_stop_pending.size(); ++axis)
            {
                // A stop callback may synchronously flush fresh motion on the
                // other axis. Re-read its state and clock after every callback.
                if (!m_mouse_axis_stop_pending[axis])
                    continue;
                std::uint64_t const now = host.callbacks->monotonic_time_ms(host.context);
                std::uint64_t const last_motion = m_mouse_axis_last_motion_ms[axis];
                if (now < last_motion || now - last_motion < 25)
                    continue;
                m_mouse_axis_stop_pending[axis] = false;
                if (host.callbacks->dispatch_mouse_stopped)
                    host.callbacks->dispatch_mouse_stopped(
                        host.context, axis == 0 ? MouseAxis::X : MouseAxis::Y);
            }
        }
    }
    m_frame_open = false;
}

void InputDispatcher::receiver_transition()
{
    m_input.clear_mouse_transients();
    m_mouse_axis_stop_pending.fill(false);
    m_mouse_axis_fractional_remainder.fill(0.0);
}

bool InputDispatcher::wants_text_input(InputDispatchHost const& host) const
{
    return host.callbacks->wants_text_input(host.context);
}

bool InputDispatcher::frame_open() const
{
    return m_frame_open;
}

InputFrame const& InputDispatcher::frame() const
{
    return m_input.frame();
}
} // namespace input
} // namespace xray
