// File:		UI_IB_Static.h
// Description:	Inheritance of UIInteractiveBackground template class with some
//				CUIStatic features
// Created:		09.02.2005
// Author:		Serge Vynnychenko
// Mail:		narrator@gsc-game.kiev.ua

// Copyright 2005 GSC Game World
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base11;
import xr.game.base16;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "UI_IB_Static.h"
#endif

void CUI_IB_Static::SetTextureOffset(float x, float y)
{
	for (int i = 0; i < S_Total; ++i)
		if (m_states[i])
			m_states[i]->SetTextureOffset(x, y);
}

void CUI_IB_Static::SetStretchTexture(bool stretch_texture)
{
	for (int i = 0; i < S_Total; ++i)
		if (m_states[i])
			m_states[i]->SetStretchTexture(stretch_texture);
}
