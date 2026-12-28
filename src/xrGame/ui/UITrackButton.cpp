#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif
/*
#include "UITrackButton.h"
#include "UITrackBar.h"
#include "../../xr_input.h"

bool CUITrackButton::OnMouseAction(float x, float y, EUIMessages mouse_action){
	CUI3tButton::OnMouseAction(x,y,mouse_action);

	if (false && m_bCursorOverWindow)
	{
		if (pInput->iGetAsyncBtnState(0))
			m_pOwner->UpdatePosRelativeToMouse();
	}
	return false;
}
*/
