////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_sound_data.cpp
//	Created 	: 02.02.2005
//  Modified 	: 02.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker sound data
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base41;
import xr.game.common11;
import xr.game.main.leaf26;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "stalker_sound_data.h"
#include "sound_user_data_visitor.h"
#include "ai/stalker/ai_stalker.h"
#endif

CStalkerSoundData::~CStalkerSoundData()
{
}

void CStalkerSoundData::accept(CSound_UserDataVisitor* visitor)
{
	if (!m_object || m_object->getDestroy())
		return;

	visitor->visit(this);
}

void CStalkerSoundData::invalidate()
{
	m_object = 0;
}
