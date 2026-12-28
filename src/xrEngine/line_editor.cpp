////////////////////////////////////////////////////////////////////////////
// Module : line_editor.cpp
// Created : 22.02.2008
// Author : Evgeniy Sokolov
// Description : line editor class implementation
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine.pure2;
import xr.r56;
#endif


#ifndef XR_MODULES
#include "stdafx.h"
#include "line_editor.h"
#include "../xrInputSystem/LegacyTextEncoding.h"
#endif

namespace text_editor
{
	line_editor::line_editor(u32 str_buffer_size)
		: m_control(str_buffer_size)
	{
	}

	line_editor::~line_editor()
	{
	}

	void line_editor::on_frame()
	{
		m_control.on_frame();
	}

	void line_editor::IR_OnKeyboardPress(int dik)
	{
		m_control.on_key_press(dik);
	}

	void line_editor::IR_OnKeyboardHold(int dik)
	{
		m_control.on_key_hold(dik);
	}

	void line_editor::IR_OnKeyboardRelease(int dik)
	{
		m_control.on_key_release(dik);
	}

	void line_editor::IR_OnKeyboardRepeat(int dik)
	{
		(void)dik;
	}

	void line_editor::IR_OnTextInput(LPCSTR utf8)
	{
		std::string legacy;
		if (utf8 && xray::input::utf8_to_cp1251(utf8, legacy))
			m_control.insert_text(legacy.c_str());
	}
} // namespace text_editor
