#pragma once
#ifndef XR_MODULES
#include "../monster_state_manager.h"
#endif

class CBurer;

class CStateManagerBurer : public CMonsterStateManager<CBurer>
{
	typedef CMonsterStateManager<CBurer> inherited;
public:
	CStateManagerBurer(CBurer* monster);
	virtual void execute();
	virtual void setup_substates();
	virtual void remove_links(CObject* object) { inherited::remove_links(object); }
};
