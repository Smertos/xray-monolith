////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_manager_properties.cpp
//	Created 	: 25.05.2004
//  Modified 	: 25.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Agent manager properties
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
import xr.game.main.leaf14;
import xr.game.main29;
import xr.game.main31;
import xr.game.main32;
import xr.game.main56;
import xr.game.main67;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "agent_manager_properties.h"
#include "agent_manager.h"
#include "agent_member_manager.h"
#include "agent_manager_space.h"
#include "ai/stalker/ai_stalker.h"
#include "memory_manager.h"
#include "item_manager.h"
#include "enemy_manager.h"
#include "danger_manager.h"
#endif

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorGlobal
//////////////////////////////////////////////////////////////////////////

CAgentManagerPropertyEvaluatorItem::_value_type CAgentManagerPropertyEvaluatorItem::evaluate()
{
	CAgentMemberManager::iterator I = m_object->member().members().begin();
	CAgentMemberManager::iterator E = m_object->member().members().end();
	for (; I != E; ++I)
	{
		VERIFY(*I);
		if ((*I)->object().memory().item().selected())
			return (true);
	}
	return (false);
}

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorEnemy
//////////////////////////////////////////////////////////////////////////

CAgentManagerPropertyEvaluatorEnemy::_value_type CAgentManagerPropertyEvaluatorEnemy::evaluate()
{
	CAgentMemberManager::iterator I = m_object->member().combat_members().begin();
	CAgentMemberManager::iterator E = m_object->member().combat_members().end();
	for (; I != E; ++I)
	{
		VERIFY(*I);
		if ((*I)->object().memory().enemy().selected())
			return (true);
	}
	return (false);
}

//////////////////////////////////////////////////////////////////////////
// CAgentManagerPropertyEvaluatorDanger
//////////////////////////////////////////////////////////////////////////

CAgentManagerPropertyEvaluatorDanger::_value_type CAgentManagerPropertyEvaluatorDanger::evaluate()
{
	CAgentMemberManager::iterator I = m_object->member().members().begin();
	CAgentMemberManager::iterator E = m_object->member().members().end();
	for (; I != E; ++I)
	{
		VERIFY(*I);
		if ((*I)->object().memory().danger().selected())
			return (true);
	}
	return (false);
}
