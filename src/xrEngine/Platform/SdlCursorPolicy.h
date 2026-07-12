#pragma once

#include "../../xrPlatformRuntime/PlatformRuntime.h"

namespace xray
{
namespace platform
{
namespace detail
{
struct SdlEffectiveCursorPolicy
{
    bool relative = false;
    bool grabbed = false;
    bool captured = false;
    bool visible = true;
};

class SdlCursorPolicy
{
public:
    void initialize_focus(bool focused) { m_focused = focused; }
    void focus_gained() { m_focused = true; }
    void focus_lost()
    {
        m_focused = false;
        m_input_active = false;
    }

    void request_mode(CursorMode mode) { m_requested_mode = mode; }
    void request_capture(bool enabled) { m_requested_capture = enabled; }
    void request_visibility(bool visible) { m_requested_visible = visible; }
    void set_input_active(bool active) { m_input_active = active; }

    CursorMode requested_mode() const { return m_requested_mode; }

    SdlEffectiveCursorPolicy effective() const
    {
        bool const enabled = m_focused && m_input_active;
        bool const relative = enabled && m_requested_mode == CursorMode::Relative;
        return {
            relative,
            enabled && m_requested_mode != CursorMode::Normal,
            enabled && m_requested_capture,
            enabled ? m_requested_visible && !relative : true,
        };
    }

private:
    bool m_focused = false;
    // Preserve pre-migration startup behavior. Focus loss closes this gate;
    // focus gain alone intentionally does not reopen it.
    bool m_input_active = true;
    CursorMode m_requested_mode = CursorMode::Normal;
    bool m_requested_capture = false;
    bool m_requested_visible = true;
};
} // namespace detail
} // namespace platform
} // namespace xray
