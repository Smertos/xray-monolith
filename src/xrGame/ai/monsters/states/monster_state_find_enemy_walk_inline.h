#pragma once

#define TEMPLATE_SPECIALIZATION template <\
	typename _Object\
>

#define CStateMonsterFindEnemyWalkAbstract CStateMonsterFindEnemyWalkAround<_Object>

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
TEMPLATE_SPECIALIZATION
void CStateMonsterFindEnemyWalkAbstract::execute()
{
	this->object->set_action(ACT_STAND_IDLE);
	this->object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
