////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_corpse_manager.cpp
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent corpse manager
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
import xr.game.base41;
import xr.game.common11;
import xr.game.main.leaf13;
import xr.game.main29;
import xr.game.main31;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "agent_corpse_manager.h"
#include "member_order.h"
#include "ai/stalker/ai_stalker.h"
#include "memory_manager.h"
#include "visual_memory_manager.h"
#include "agent_manager.h"
#include "agent_member_manager.h"
#endif

struct CRemoveMemberCorpsesPredicate
{
	IC bool operator()(CMemberCorpse& corpse) const
	{
		return (!!corpse.reactor());
	}
};

struct CRemoveOfflineCorpsesPredicate
{
	CObject* m_object;
	IC CRemoveOfflineCorpsesPredicate(CObject* object)
	{
		VERIFY(object);
		m_object = object;
	}

	IC bool operator()(CMemberCorpse& corpse) const
	{
		return (corpse.corpse()->ID() == m_object->ID());
	}
};

bool CAgentCorpseManager::process_corpse(CMemberOrder& member)
{
	float min_dist_sqr = flt_max;
	CMemberCorpse* best_corpse = 0;
	xr_vector<CMemberCorpse>::iterator I = m_corpses.begin();
	xr_vector<CMemberCorpse>::iterator E = m_corpses.end();
	for (; I != E; ++I)
	{
		if (!member.object().memory().visual().visible_now((*I).corpse()))
			continue;

		float dist_sqr = (*I).corpse()->Position().distance_to_sqr(member.object().Position());
		if (dist_sqr < min_dist_sqr)
		{
			if (
				(*I).reactor() &&
				((*I).reactor()->Position().distance_to_sqr((*I).corpse()->Position()) <= min_dist_sqr)
			)
				continue;
			min_dist_sqr = dist_sqr;
			best_corpse = &*I;
		}
	}

	if (!best_corpse)
		return (false);

	best_corpse->reactor(&member.object());
	return (true);
}

void CAgentCorpseManager::react_on_member_death()
{
	for (;;)
	{
		bool changed = false;
		CAgentMemberManager::MEMBER_STORAGE::iterator I = object().member().combat_members().begin();
		CAgentMemberManager::MEMBER_STORAGE::iterator E = object().member().combat_members().end();
		for (; I != E; ++I)
			if (!(*I)->member_death_reaction().m_processing)
				changed = process_corpse(**I);

		if (!changed)
			break;
	}

	{
		MEMBER_CORPSES::iterator I = m_corpses.begin();
		MEMBER_CORPSES::iterator E = m_corpses.end();
		for (; I != E; ++I)
		{
			if (!(*I).reactor())
				continue;

			CMemberOrder::CMemberDeathReaction& reaction = object()
			                                               .member().member((*I).reactor()).member_death_reaction();
			reaction.m_member = (*I).corpse();
			reaction.m_time = (*I).time();
			reaction.m_processing = true;
		}

		m_corpses.erase(
			std::remove_if(
				m_corpses.begin(),
				m_corpses.end(),
				CRemoveMemberCorpsesPredicate()
			),
			m_corpses.end()
		);
	}
}

void CAgentCorpseManager::remove_links(CObject* object)
{
	m_corpses.erase(
		std::remove_if(
			m_corpses.begin(),
			m_corpses.end(),
			CRemoveOfflineCorpsesPredicate(object)
		),
		m_corpses.end()
	);
}

void CAgentCorpseManager::update()
{
}
