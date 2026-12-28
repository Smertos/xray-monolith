#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
#define TEMPLATE_SPECIALIZATION template < typename _Object>
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base24;
import xr.game.base38;
import xr.game.main38;
import xr.game.main39;
import xr.game.monsters.leaf;
import xr.game.monsters.leaf6;
import xr.game.monsters.leaf7;
import xr.game.monsters4;
import xr.game.monsters5;
import xr.game.monsters6;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "zombie.h"
#include "zombie_state_manager.h"

#include "../control_animation_base.h"
#include "../control_direction_base.h"
#include "../control_movement_base.h"
#include "../control_path_builder_base.h"

#include "../states/monster_state_rest.h"
#include "../states/monster_state_attack.h"
#include "../states/monster_state_eat.h"
#include "../states/monster_state_hear_int_sound.h"
#endif
#include "zombie_state_attack_run.h"
#ifndef XR_MODULES
#include "../../../EntityCondition.h"
#include "../../../detail_path_manager.h"
#include "../states/monster_state_controlled.h"
#include "../states/monster_state_help_sound.h"
#endif

CStateManagerZombie::CStateManagerZombie(CZombie* obj) : inherited(obj)
{
	add_state(eStateRest, xr_new<CStateMonsterRest<CZombie>>(obj));
	add_state(
		eStateAttack,
		xr_new<CStateMonsterAttack<CZombie>>(obj,
		                                     xr_new<CStateZombieAttackRun<CZombie>>(obj),
		                                     xr_new<CStateMonsterAttackMelee<CZombie>>(obj)
		)
	);
	add_state(eStateEat, xr_new<CStateMonsterEat<CZombie>>(obj));
	add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CZombie>>(obj));
	add_state(eStateControlled, xr_new<CStateMonsterControlled<CZombie>>(obj));
	add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CZombie>>(obj));
}

CStateManagerZombie::~CStateManagerZombie()
{
}

void CStateManagerZombie::execute()
{
	if (object->com_man().ta_is_active()) return;

	u32 state_id = u32(-1);

	if (!object->is_under_control())
	{
		const CEntityAlive* enemy = object->EnemyMan.get_enemy();

		if (enemy)
		{
			state_id = eStateAttack;
		}
		else if (check_state(eStateHearHelpSound))
		{
			state_id = eStateHearHelpSound;
		}
		else if (object->hear_interesting_sound || object->hear_dangerous_sound)
		{
			state_id = eStateHearInterestingSound;
		}
		else
		{
			if (can_eat()) state_id = eStateEat;
			else state_id = eStateRest;
		}
	}
	else state_id = eStateControlled;

	// установить текущее состояние
	select_state(state_id);

	// выполнить текущее состояние
	get_state_current()->execute();

	prev_substate = current_substate;
}
