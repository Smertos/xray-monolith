#pragma once
#ifndef XR_MODULES
#include "../monster_state_manager.h"
#endif

class CPseudoGigant;

class CStateManagerGigant : public CMonsterStateManager<CPseudoGigant>
{
	typedef CMonsterStateManager<CPseudoGigant> inherited;
public:

	CStateManagerGigant(CPseudoGigant* monster);
	virtual void execute();
	virtual void remove_links(CObject* object) { inherited::remove_links(object); }
};
