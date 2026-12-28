////////////////////////////////////////////////////////////////////////////
// Module : line_editor.h
// Created : 22.02.2008
// Author : Evgeniy Sokolov
// Description : line editor class, controller of line_edit_control
////////////////////////////////////////////////////////////////////////////

#ifndef LINE_EDITOR_H_INCLUDED
#define LINE_EDITOR_H_INCLUDED

#ifndef XR_MODULES
#include "IInputReceiver.h"
#include "line_edit_control.h"
#endif

namespace text_editor
{
	class line_editor : public IInputReceiver
	{
	public:
		line_editor(u32 str_buffer_size);
		virtual ~line_editor();

		IC line_edit_control& control() { return m_control; }

		void on_frame();

	protected:
		virtual void IR_OnKeyboardPress(int dik) override;
		virtual void IR_OnKeyboardHold(int dik) override;
		virtual void IR_OnKeyboardRelease(int dik) override;
		void IR_OnKeyboardRepeat(int dik) override;
		bool IR_WantsTextInput() const override { return true; }
		void IR_OnTextInput(LPCSTR utf8) override;
		void IR_OnTextComposition(LPCSTR, int, int) override {}

	private:
		line_edit_control m_control;
	}; // class line_editor
} // namespace text_editor

#endif // LINE_EDITOR_H_INCLUDED
