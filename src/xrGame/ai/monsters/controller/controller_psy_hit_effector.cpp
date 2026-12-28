#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine10;
import xr.game.base16;
import xr.game.monsters.leaf4;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif
#include "controller_psy_hit_effector.h"


//void CPsyHitEffectorPP::load(LPCSTR section)
//{
//	inherited::load(section);
//
//	m_attack_perc	= pSettings->r_float(section,"attack");
//	m_release_perc	= pSettings->r_float(section,"release");
//}
//
//bool CPsyHitEffectorPP::check_completion()
//{
//	return (smth);
//}
//
//bool CPsyHitEffectorPP::check_start_conditions()
//{
//	return (m_dist < m_radius * m_r_max_perc);
//}	
//
//void CPsyHitEffectorPP::update_factor()
//{
//	float factor;
//	factor = (m_radius * m_r_max_perc - m_dist) / (m_radius * m_r_max_perc - m_radius * m_r_min_perc);
//	clamp(factor,0.01f,1.0f);
//
//	m_effector->set_factor(factor);
//}
//
//
//CPPEffectorControlled *CPsyHitEffectorPP::create_effector()
//{
//	return xr_new<CPPEffectorControlled>(this,m_state);
//}


//////////////////////////////////////////////////////////////////////////
// Alien Camera Effector
//////////////////////////////////////////////////////////////////////////
