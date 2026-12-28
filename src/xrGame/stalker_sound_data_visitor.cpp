////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_sound_data_visitor.cpp
//	Created 	: 02.02.2005
//  Modified 	: 02.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker sound data visitor
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base35;
import xr.game.base39;
import xr.game.base41;
import xr.game.common11;
import xr.game.main.leaf26;
import xr.game.main29;
import xr.game.main31;
import xr.game.main56;
import xr.game.main64;
import xr.game.main65;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "stalker_sound_data_visitor.h"
#include "ai/stalker/ai_stalker.h"
#include "stalker_sound_data.h"
#include "agent_manager.h"
#include "agent_member_manager.h"
#include "memory_manager.h"
#include "hit_memory_manager.h"
#include "visual_memory_manager.h"
#include "enemy_manager.h"
#include "danger_manager.h"
#endif

CStalkerSoundDataVisitor::~CStalkerSoundDataVisitor()
{
}

void CStalkerSoundDataVisitor::visit(CStalkerSoundData* data)
{
	if (object().memory().enemy().selected())
		return;

	if (object().is_relation_enemy(&data->object()))
		return;

	if (!data->object().memory().enemy().selected())
	{
		if (!object().memory().danger().selected() && data->object().memory().danger().selected())
			object().memory().danger().add(*data->object().memory().danger().selected());
		return;
	}

	if (data->object().memory().enemy().selected()->getDestroy())
		return;

	if (!object().is_relation_enemy(data->object().memory().enemy().selected()))
		return;

	if (!data->object().g_Alive())
		return;

	if (!object().g_Alive())
		return;
#ifdef DEBUG
	Msg								("%s : Adding fiction hit by sound info from stalker %s",*object().cName(),*data->object().cName());
#endif //#ifdef DEBUG
	object().memory().make_object_visible_somewhen(data->object().memory().enemy().selected());

	//	const MemorySpace::CHitObject	*m = data->object().memory().hit().hit(data->object().memory().enemy().selected());
	//	if (!m)
	//		return;
	//	object().memory().hit().add		(*m);
}
