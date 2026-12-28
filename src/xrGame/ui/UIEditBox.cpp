// CUIEditBox.cpp: ввод строки с клавиатуры
// 
//////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine18;
import xr.engine23;
import xr.game.base11;
import xr.game.base16;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "xrInputContract/InputCodes.h"
#include "UIEditBox.h"
#include "UIFrameLineWnd.h"
#endif


CUIEditBox::CUIEditBox()
	: m_frameLine(NULL)
{
}

void CUIEditBox::InitCustomEdit(Fvector2 pos, Fvector2 size)
{
	if (m_frameLine)
	{
		m_frameLine->SetWndPos(Fvector2().set(0, 0));
		m_frameLine->SetWndSize(size);
	}
	CUICustomEdit::InitCustomEdit(pos, size);
}

void CUIEditBox::InitTextureEx(LPCSTR texture, LPCSTR shader)
{
	if (!m_frameLine)
	{
		m_frameLine = xr_new<CUIFrameLineWnd>();
		AttachChild(m_frameLine);
		m_frameLine->SetAutoDelete(true);
	}
	m_frameLine->InitTexture(texture, shader);
	m_frameLine->SetWndPos(Fvector2().set(0, 0));
	m_frameLine->SetWndSize(GetWndSize());
}

void CUIEditBox::InitTexture(LPCSTR texture)
{
	InitTextureEx(texture, "hud\\default");
}

void CUIEditBox::SetCurrentOptValue()
{
	CUIOptionsItem::SetCurrentOptValue();
	SetText(GetOptStringValue());
}

void CUIEditBox::SaveOptValue()
{
	CUIOptionsItem::SaveOptValue();
	SaveOptStringValue(GetText());
}

void CUIEditBox::SaveBackUpOptValue()
{
	CUIOptionsItem::SaveBackUpOptValue();
	m_opt_backup_value = GetText();
}

void CUIEditBox::UndoOptValue()
{
	SetText(m_opt_backup_value.c_str());
	CUIOptionsItem::UndoOptValue();
}

bool CUIEditBox::IsChangedOptValue() const
{
	return 0 != xr_strcmp(m_opt_backup_value.c_str(), GetText());
}
