#pragma once

#include "psy_dog_state_psy_attack_hide.h"

#define TEMPLATE_SPECIALIZATION template <\
	typename _Object\
>

#define CStatePsyDogPsyAttackAbstract CStatePsyDogPsyAttack<_Object>

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
TEMPLATE_SPECIALIZATION
CStatePsyDogPsyAttackAbstract::CStatePsyDogPsyAttack(_Object* obj) : inherited(obj)
{
	this->add_state(eStateAttack_HideInCover, xr_new<CStatePsyDogHide<_Object>>(obj));
}

TEMPLATE_SPECIALIZATION
void CStatePsyDogPsyAttackAbstract::reselect_state()
{
	this->select_state(eStateAttack_HideInCover);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif


#undef TEMPLATE_SPECIALIZATION
#undef CStatePsyDogPsyAttackAbstract
