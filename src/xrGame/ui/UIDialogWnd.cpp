#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.common5;
import xr.game.main17;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "UIDialogWnd.h"
#include "UICursor.h"
#endif

CUIDialogWnd::CUIDialogWnd()
{
	m_pParentHolder = NULL;
	m_bWorkInPause = false;
	m_bShowMe = false;
	m_bAllowMovement = false;
	m_bNeedCursor = true;
	m_bNeedCenterCursor = true;
}

CUIDialogWnd::~CUIDialogWnd()
{
}

void CUIDialogWnd::Show(bool status)
{
	inherited::Show(status);

	if (status)
		ResetAll();
}

bool CUIDialogWnd::OnKeyboardHold(int dik)
{
	if (!IR_process()) return false;
	return inherited::OnKeyboardHold(dik);
}

bool CUIDialogWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
	if (!IR_process()) return false;
	if (inherited::OnKeyboardAction(dik, keyboard_action))
		return true;
	return false;
}

bool CUIDialogWnd::IR_process()
{
	if (!IsEnabled()) return false;

	if (GetHolder() && GetHolder()->IgnorePause()) return true;

	if (Device.Paused() && !WorkInPause()) return false;

	return true;
}

CDialogHolder* CurrentDialogHolder();

void CUIDialogWnd::ShowDialog(bool bDoHideIndicators)
{
	if (!IsShown())
		CurrentDialogHolder()->StartDialog(this, bDoHideIndicators);
}

void CUIDialogWnd::HideDialog()
{
	//R_ASSERT2(IsShown(), "dialog already hidden");
	if (IsShown() && GetHolder())
		GetHolder()->StopDialog(this);
}