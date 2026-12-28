#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine23;
import xr.game.base11;
import xr.game.base16;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif

#include "UIEditBoxEx.h"
#ifndef XR_MODULES
#include "UIFrameWindow.h"
#endif


CUIEditBoxEx::CUIEditBoxEx()
{
	m_pFrameWindow = xr_new<CUIFrameWindow>();
	AttachChild(m_pFrameWindow);

	TextItemControl()->SetTextComplexMode(true);
}

CUIEditBoxEx::~CUIEditBoxEx()
{
	xr_delete(m_pFrameWindow);
}

void CUIEditBoxEx::InitCustomEdit(Fvector2 pos, Fvector2 size)
{
	m_pFrameWindow->SetWndSize(size);
	m_pFrameWindow->SetWndPos(Fvector2().set(0, 0));
	CUICustomEdit::InitCustomEdit(pos, size);
}

void CUIEditBoxEx::InitTextureEx(LPCSTR texture, LPCSTR shader)
{
	m_pFrameWindow->InitTextureEx(texture, shader);
}

void CUIEditBoxEx::InitTexture(LPCSTR texture)
{
	m_pFrameWindow->InitTexture(texture);
}
