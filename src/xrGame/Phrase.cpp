///////////////////////////////////////////////////////////////
// Phrase.cpp
// класс, описывающий фразу (элемент диалога)
///////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.game.base16;
import xr.game.base21;
import xr.game.base3;
import xr.game.base41;
import xr.game.base6;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "Phrase.h"

#include "ai_space.h"
#include "GameObject.h"
#include "script_game_object.h"
#endif

CPhrase::CPhrase()
	: m_b_finalizer(false), m_ID(""), m_iGoodwillLevel(0)
{
}

CPhrase::~CPhrase()
{
}

LPCSTR CPhrase::GetText() const
{
	return m_text.c_str();
}

LPCSTR CPhrase::GetScriptText() const
{
	return m_script_text_val.c_str();
}

bool CPhrase::IsDummy() const
{
	//	if( (xr_strlen(GetText()) == 0) && (xr_strlen( GetScriptText() ) == 0) )
	if ((m_text.size() == 0) && (m_script_text_val.size() == 0) && (m_script_text_id.size() == 0))
	{
		return true;
	}

	return false;
}
