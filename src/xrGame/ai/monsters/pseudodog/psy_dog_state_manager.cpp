#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.game.base16;
import xr.game.base20;
import xr.game.base21;
import xr.game.base38;
import xr.game.base41;
import xr.game.common7;
import xr.game.main35;
import xr.game.main36;
import xr.game.main38;
import xr.game.monsters.leaf;
import xr.game.monsters.leaf4;
import xr.game.monsters4;
import xr.game.monsters5;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "psy_dog.h"
#include "psy_dog_state_manager.h"
#include "../../../Actor.h"
#include "../control_direction_base.h"
#include "../control_movement_base.h"
#include "../control_path_builder_base.h"
#include "../control_animation_base.h"
#include "../../../ai_object_location.h"
#include "../../../sound_player.h"
#include "../../../level_graph.h"
#endif

#include "psy_dog_state_psy_attack.h"

CStateManagerPsyDog::CStateManagerPsyDog(CAI_PseudoDog* monster) : inherited(monster)
{
	//	add_state(eStateAttack_Psy,	 xr_new<CStatePsyDogPsyAttack<CAI_PseudoDog> >	 (monster));
}

void CStateManagerPsyDog::execute()
{
	// 	const CEntityAlive* enemy	= object->EnemyMan.get_enemy();
	// 
	// 	if (enemy && smart_cast<const CActor*>(enemy) && smart_cast<CPsyDog*>(object)->must_hide()) {
	// 		
	// 		select_state(eStateAttack_Psy); 
	// 	
	// 		// выполнить текущее состояние
	// 		get_state_current()->execute();
	// 
	// 		prev_substate = current_substate;
	// 	} else {
	inherited::execute();
	//	}
}
