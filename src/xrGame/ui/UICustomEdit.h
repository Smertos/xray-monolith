#pragma once

#ifndef XR_MODULES
#include "UIStatic.h"
#endif
#include "../../xrEngine/line_edit_control.h"

namespace text_editor
{
	class ENGINE_API line_edit_control;
};

class CUICustomEdit : public CUIStatic
{
private:
	typedef CUIStatic inherited;

public:
	CUICustomEdit();
	virtual ~CUICustomEdit();

	void Init(u32 max_char_count, bool number_only_mode = false, bool read_mode = false, bool fn_mode = false);

	virtual void InitCustomEdit(Fvector2 pos, Fvector2 size);
	virtual void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = NULL) override;

	virtual bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
	virtual bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
	virtual bool OnKeyboardHold(int dik) override;
	bool WantsTextInput() const override;
	bool OnTextInput(LPCSTR utf8) override;
	bool OnTextComposition(LPCSTR text, int start, int length) override;

	virtual void OnFocusLost() override;
	virtual void Update() override;
	virtual void Draw() override;
	virtual void Show(bool status) override;

	void CaptureFocus(bool bCapture);
	void SetNextFocusCapturer(CUICustomEdit* next_capturer) { m_next_focus_capturer = next_capturer; };

	void ClearText();
	virtual void SetText(LPCSTR str);
	virtual LPCSTR GetText() const;

	virtual void Enable(bool status) override;

	void SetPasswordMode(bool mode = true);

protected:
	void Register_callbacks();

	void xr_stdcall nothing();
	void xr_stdcall press_escape();
	void xr_stdcall press_commit();
	void xr_stdcall press_tab();

protected:
	typedef fastdelegate::FastDelegate0<void> Callback;

	enum { EDIT_BUF_SIZE = 256 };

	text_editor::line_edit_control* m_editor_control;
	text_editor::line_edit_control& ec();
	text_editor::line_edit_control const& ec() const;

	u32 m_last_key_state_time;
	char m_out_str[EDIT_BUF_SIZE];
	float m_dx_cur;

	bool m_bInputFocus;
	bool m_force_update;
	bool m_read_mode;
	xr_string m_preedit_text;
	int m_preedit_start = 0;
	int m_preedit_length = 0;

	CUICustomEdit* m_next_focus_capturer;
};
