#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.common10;
import xr.game.common8;
import xr.game.main36;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "monster_corpse_manager.h"
#include "basemonster/base_monster.h"
#include "../../ai_object_location.h"
#endif

CMonsterCorpseManager::CMonsterCorpseManager()
{
	vertex = 0;
	time_last_seen = 0;
	monster = 0;
	corpse = 0;
	forced = false;
}

CMonsterCorpseManager::~CMonsterCorpseManager()
{
}

void CMonsterCorpseManager::init_external(CBaseMonster* M)
{
	monster = M;
}

void CMonsterCorpseManager::update()
{
	if (forced)
	{
		if (corpse->m_fFood < 1)
		{
			corpse = 0;
			return;
		}
	}
	else
	{
		corpse = monster->CorpseMemory.get_corpse();

		if (corpse)
		{
			SMonsterCorpse corpse_info = monster->CorpseMemory.get_corpse_info();
			position = corpse_info.position;
			vertex = corpse_info.vertex;
			time_last_seen = corpse_info.time;
		}
	}
}

void CMonsterCorpseManager::force_corpse(const CEntityAlive* corpse)
{
	this->corpse = corpse;
	position = corpse->Position();
	vertex = corpse->ai_location().level_vertex_id();
	time_last_seen = Device.dwTimeGlobal;

	forced = true;
}

void CMonsterCorpseManager::unforce_corpse()
{
	corpse = monster->CorpseMemory.get_corpse();

	if (corpse)
	{
		SMonsterCorpse corpse_info = monster->CorpseMemory.get_corpse_info();
		position = corpse_info.position;
		vertex = corpse_info.vertex;
		time_last_seen = corpse_info.time;
	}

	forced = false;
}

void CMonsterCorpseManager::reinit()
{
	corpse = 0;
	forced = false;
	time_last_seen = 0;
}

void CMonsterCorpseManager::remove_links(CObject* O)
{
	if (corpse == O)
	{
		corpse = NULL;
	}
}
