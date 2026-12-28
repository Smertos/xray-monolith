#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.engine7;
import xr.game.base14;
import xr.game.base16;
import xr.game.base21;
import xr.game.base29;
import xr.game.base35;
import xr.game.base38;
import xr.game.base39;
import xr.game.base41;
import xr.game.common9;
import xr.game.main.leaf14;
import xr.game.main36;
import xr.game.main38;
import xr.game.main39;
import xr.game.main67;
import xr.game.monsters7;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "ai_rat.h"
#include "../../ai_monsters_misc.h"
#include "../../../game_level_cross_table.h"
#include "../../../game_graph.h"
#include "ai_rat_space.h"
#include "../../../../Include/xrRender/KinematicsAnimated.h"
#include "../../../detail_path_manager.h"
#include "../../../memory_manager.h"
#include "../../../enemy_manager.h"
#include "../../../item_manager.h"
#include "../../../memory_space.h"
#include "../../../ai_object_location.h"
#include "../../../movement_manager.h"
#include "../../../sound_player.h"
#include "ai_rat_impl.h"
#include "../../../ai_space.h"
#endif

void CAI_Rat::init_state_under_fire()
{
	if (!switch_if_enemy() && get_if_dw_time() && m_tLastSound.dwTime >= m_dwLastUpdateTime)
	{
		Fvector tTemp;
		tTemp.setHP(-movement().m_body.current.yaw, -movement().m_body.current.pitch);
		tTemp.normalize_safe();
		tTemp.mul(m_fUnderFireDistance);
		m_tSpawnPosition.add(Position(), tTemp);
	}
	m_tGoalDir = m_tSpawnPosition;
}

void CAI_Rat::init_free_recoil()
{
	m_dwLostRecoilTime = Device.dwTimeGlobal;
	m_tRecoilPosition = m_tLastSound.tSavedPosition;
	if (!switch_if_enemy() && !switch_if_time())
	{
		Fvector tTemp;
		tTemp.setHP(-movement().m_body.current.yaw, -movement().m_body.current.pitch);
		tTemp.normalize_safe();
		tTemp.mul(m_fUnderFireDistance);
		m_tSpawnPosition.add(Position(), tTemp);
	}
}

void CAI_Rat::init_free_active()
{
	if (bfCheckIfGoalChanged())
	{
		if (Position().distance_to(m_home_position) > m_fMaxHomeRadius)
			m_fSpeed = m_fSafeSpeed = m_fMaxSpeed;
		vfChooseNewSpeed();
	}
}
