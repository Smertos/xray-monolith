#pragma once

#ifndef XR_MODULES
#include "controller_psy_hit.h"
#endif

#define TEMPLATE_SPECIALIZATION template <\
	typename _Object\
>

#define CStateControllerTubeAbstract CStateControllerTube<_Object>

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
TEMPLATE_SPECIALIZATION
void CStateControllerTubeAbstract::execute()
{
	this->object->control().activate(ControlCom::eComCustom1);
	this->object->set_action(ACT_STAND_IDLE);
}

#define SEE_ENEMY_DURATION 1000

TEMPLATE_SPECIALIZATION
bool CStateControllerTubeAbstract::check_start_conditions()
{
	if (this->object->EnemyMan.see_enemy_duration() < SEE_ENEMY_DURATION) return false;
	if (!this->object->m_psy_hit->check_start_conditions()) return false;

	return true;
}

TEMPLATE_SPECIALIZATION
bool CStateControllerTubeAbstract::check_completion()
{
	return (!this->object->m_psy_hit->is_active());
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

#undef TEMPLATE_SPECIALIZATION
#undef CStateControllerTubeAbstract
