#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base10;
import xr.game.base16;
import xr.game.ui7;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "UIRadioButton.h"
#include "UILines.h"
#endif


void CUIRadioButton::InitButton(Fvector2 pos, Fvector2 size)
{
	inherited::InitButton(pos, size);

	TextItemControl();
	CUI3tButton::InitTexture("ui_radio");
	Fvector2 sz = m_background->Get(S_Enabled)->GetStaticItem()->GetSize();
	TextItemControl()->m_TextOffset.x = sz.x;

	CUI3tButton::InitButton(pos, Fvector2().set(size.x, sz.y - 5.0f));

	TextItemControl()->m_wndPos.set(pos);
	TextItemControl()
		->m_wndSize.set(Fvector2().set(size.x, m_background->Get(S_Enabled)->GetStaticItem()->GetSize().y));
}

void CUIRadioButton::InitTexture(LPCSTR tex_name)
{
	// do nothing
}
