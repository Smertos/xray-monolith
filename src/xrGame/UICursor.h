#pragma once

#include "ui_base.h"
#include "../xrPlatformRuntime/PlatformRuntime.h"
class CUIStatic;

class CUICursor : public pureRender,
                  public pureScreenResolutionChanged
{
	bool bVisible;
	Fvector2 vPos;
	Fvector2 vPrevPos;
	bool m_b_use_win_cursor;
	xray::platform::CursorMode m_saved_cursor_mode;
	bool m_has_saved_cursor_mode;
	CUIStatic* m_static;
	void InitInternal();
public:
	CUICursor();
	virtual ~CUICursor();
	virtual void OnRender();

	Fvector2 GetCursorPositionDelta();

	Fvector2 GetCursorPosition();
	void SetUICursorPosition(Fvector2 pos);
	void UpdateCursorPosition(int _dx, int _dy);
	virtual void OnScreenResolutionChanged();

	bool IsVisible() { return bVisible; }
	void Show();
	void Hide();
};
