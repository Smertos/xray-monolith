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
	// Where the system had its pointer when this one last followed it.
	Fvector2 m_system_position;
	bool m_b_use_win_cursor;
	CUIStatic* m_static;
	void InitInternal();
	static Fvector2 SystemPosition();
public:
	CUICursor();
	virtual ~CUICursor();
	virtual void OnRender();

	Fvector2 GetCursorPositionDelta();

	Fvector2 GetCursorPosition();
	void SetUICursorPosition(Fvector2 pos);
	void UpdateCursorPosition(int _dx, int _dy);
	void FollowSystemPointer();
	virtual void OnScreenResolutionChanged();

	bool IsVisible() { return bVisible; }
	void Show();
	void Hide();
};
