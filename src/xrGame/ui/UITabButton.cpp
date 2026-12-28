#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.ui7;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "UITabButton.h"
#endif

CUITabButton::CUITabButton()
{
}

CUITabButton::~CUITabButton()
{
}

bool CUITabButton::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
	return CUIWindow::OnMouseAction(x, y, mouse_action);
}

bool CUITabButton::OnMouseDown(int mouse_btn)
{
	if (mouse_btn == MOUSE_1)
	{
		GetMessageTarget()->SendMessage(this, TAB_CHANGED, NULL);
		return true;
	}
	else
		return false;
}

void CUITabButton::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
	if (!IsEnabled())
		return;

	switch (msg)
	{
	case TAB_CHANGED:
		if (this == pWnd)
		{
			SetButtonState(BUTTON_PUSHED);
			OnClick();
		}
		else
		{
			SetButtonState(BUTTON_NORMAL);
		}
		break;
	default:
		;
	}
}
