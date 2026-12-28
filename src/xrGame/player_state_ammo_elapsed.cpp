#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base41;
import xr.game.main52;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "player_state_ammo_elapsed.h"
#include "game_state_accumulator.h"
#include "Weapon.h"
#endif

namespace award_system
{
	player_state_ammo_elapsed::player_state_ammo_elapsed(game_state_accumulator* owner) :
		inherited(owner)
	{
	};

	u32 const player_state_ammo_elapsed::get_u32_param()
	{
		game_PlayerState* tmp_local_player = m_owner->get_local_player();
		if (!tmp_local_player)
			return u32(-1);

		CWeapon* tmp_active_weapon = m_owner->get_active_weapon(tmp_local_player);
		if (!tmp_active_weapon)
			return u32(-1);

		return static_cast<u32>(tmp_active_weapon->GetAmmoElapsed());
	}
} //namespace award_system
