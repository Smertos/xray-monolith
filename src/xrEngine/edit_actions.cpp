////////////////////////////////////////////////////////////////////////////
// Module : edit_actions.cpp
// Created : 04.03.2008
// Author : Evgeniy Sokolov
// Description : edit actions chars class implementation
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include <locale.h>
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine23;
import xr.engine25;
import xr.r56;
#endif

#ifndef XR_MODULES
#include "stdafx.h"
#include "edit_actions.h"
#include "line_edit_control.h"
#include "xr_input.h"
#endif
#include <locale.h>
#include <locale>

namespace text_editor
{
    base::base() : m_previous_action(NULL)
    {
    }

    base::~base()
    {
        xr_delete(m_previous_action);
    }

    void base::on_assign(base* const prev_action)
    {
        m_previous_action = prev_action;
    }

    void base::on_key_press(line_edit_control* const control)
    {
        if (m_previous_action)
        {
            m_previous_action->on_key_press(control);
        }
    }

    // -------------------------------------------------------------------------------------------------

    callback_base::callback_base(Callback const& callback, u32 const dik, key_state state)
    {
        m_callback = callback;
        m_run_state = state;
        m_dik = dik;
    }

    callback_base::~callback_base()
    {
    }

    static inline bool is_numpad_numkey(u32 dik)
    {
        switch (dik)
        {
        case DIK_NUMPAD0:
        case DIK_NUMPAD1:
        case DIK_NUMPAD2:
        case DIK_NUMPAD3:
        case DIK_NUMPAD4:
        case DIK_NUMPAD5:
        case DIK_NUMPAD6:
        case DIK_NUMPAD7:
        case DIK_NUMPAD8:
        case DIK_NUMPAD9:
            return true;
            break;
        }
        return false;
    }

    void callback_base::on_key_press(line_edit_control* const control)
    {
        if (control->get_key_state(m_run_state))
        {
            if (
                (!is_numpad_numkey(m_dik)) ||
                control->keypad_navigation_enabled() && (
                    (m_run_state == ks_KeypadNavigation && (!control->get_key_state(ks_Ctrl) && !control->get_key_state(ks_Alt)))
                    || (m_run_state == ks_KeypadNavigation_Ctrl && control->get_key_state(ks_Ctrl))
                    || (m_run_state == ks_KeypadNavigation_Alt && control->get_key_state(ks_Alt)))
                )
            {
                m_callback();
                return;
            }
		}
		base::on_key_press(control);
	}
	// -------------------------------------------------------------------------------------------------


	key_state_base::key_state_base(key_state state, base* type_pair)
		: m_type_pair(type_pair), m_state(state)
	{
	}

	key_state_base::~key_state_base()
	{
		xr_delete(m_type_pair);
	}

	void key_state_base::on_key_press(line_edit_control* const control)
	{
		control->set_key_state(m_state, true);
		if (m_type_pair)
			m_type_pair->on_key_press(control);
	}
} // namespace text_editor
