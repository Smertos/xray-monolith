////////////////////////////////////////////////////////////////////////////
//	Module 		: base_monster_anim.cpp
//	Created 	: 22.05.2003
//  Modified 	: 23.09.2003
//	Author		: Serge Zhem
//	Description : Animations for monsters of biting class 
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine7;
import xr.game.base16;
import xr.game.base37;
import xr.game.base38;
import xr.game.common10;
import xr.game.main38;
import xr.game.monsters4;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "base_monster.h"
#include "../../../../Include/xrRender/KinematicsAnimated.h"
#include "../../../sound_player.h"
#include "../../../ai_monster_space.h"
#include "../control_animation_base.h"
#endif

// Установка анимации
void CBaseMonster::SelectAnimation(const Fvector&/**_view/**/, const Fvector&/**_move/**/, float /**speed/**/)
{
	control().animation().update_frame();
}
