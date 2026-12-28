////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_death_actions.cpp
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker death action classes
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine18;
import xr.game.base16;
import xr.game.base28;
import xr.game.base35;
import xr.game.base37;
import xr.game.base41;
import xr.game.common11;
import xr.game.main.leaf28;
import xr.game.main30;
import xr.game.main5;
import xr.game.main58;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "stalker_death_actions.h"
#include "ai/stalker/ai_stalker.h"
#include "stalker_decision_space.h"
#include "script_game_object.h"
#include "movement_manager_space.h"
#include "detail_path_manager_space.h"
#include "stalker_movement_manager_smart_cover.h"
#include "Inventory.h"
#include "Weapon.h"
#include "xr_level_controller.h"
#endif
#include "clsid_game.h"
#ifndef XR_MODULES
#include "CharacterPhysicsSupport.h"
#include "WeaponMagazined.h"
#endif

using namespace StalkerDecisionSpace;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDead
//////////////////////////////////////////////////////////////////////////

CStalkerActionDead::CStalkerActionDead(CAI_Stalker* object, LPCSTR action_name) :
	inherited(object, action_name)
{
}

bool CStalkerActionDead::fire() const
{
	if (object().inventory().TotalWeight() <= 0)
		return (false);

	CWeapon* weapon = smart_cast<CWeapon*>(object().inventory().ActiveItem());
	if (!weapon)
		return (false);

	if (!weapon->GetAmmoElapsed())
		return (false);

	if (!object().hammer_is_clutched())
		return (false);

	if (!object().character_physics_support()->can_drop_active_weapon())
		return (true);

	if (Device.dwTimeGlobal - object().GetLevelDeathTime() > 500)
		return (false);

	return (true);
}

void CStalkerActionDead::initialize()
{
	inherited::initialize();

	if (object().getDestroy())
		return;

	if (!fire())
		return;

	object().inventory().Action(kWPN_FIRE,CMD_START);

	u16 active_slot = object().inventory().GetActiveSlot();
	if (active_slot == INV_SLOT_3)
	{
		CInventoryItem* item = object().inventory().ItemFromSlot(active_slot);
		if (item)
		{
			CWeaponMagazined* weapon = smart_cast<CWeaponMagazined*>(item);
			VERIFY(weapon);
			weapon->SetQueueSize(weapon->GetAmmoElapsed());
		}
	}

	u16 I = object().inventory().FirstSlot();
	u16 E = object().inventory().LastSlot();
	for (; I <= E; ++I)
	{
		if (I == BOLT_SLOT)
			continue;

		if (I == object().inventory().GetActiveSlot())
			continue;

		PIItem item = object().inventory().ItemFromSlot(I);
		if (item)
			object().inventory().Ruck(item);
	}
}

void CStalkerActionDead::execute()
{
	inherited::execute();

	if (object().getDestroy())
		return;

	object().movement().enable_movement(false);

	if (fire())
		return;

	if (!object().character_physics_support()->can_drop_active_weapon())
		return;

	u16 I = object().inventory().FirstSlot();
	u16 E = object().inventory().LastSlot();
	for (; I <= E; ++I)
	{
		if (I == BOLT_SLOT)
			continue;

		PIItem item = object().inventory().ItemFromSlot(I);
		if (!item)
			continue;

		if (I == object().inventory().GetActiveSlot())
		{
			item->SetDropManual(TRUE);
			continue;
		}
		object().inventory().Ruck(item);
	}


	set_property(eWorldPropertyDead, true);
}
