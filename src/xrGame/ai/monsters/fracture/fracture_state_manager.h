#pragma once
#ifndef XR_MODULES
#include "../monster_state_manager.h"
#endif

class CFracture;

class CStateManagerFracture : public CMonsterStateManager<CFracture>
{
	typedef CMonsterStateManager<CFracture> inherited;

public:
	CStateManagerFracture(CFracture* obj);
	virtual ~CStateManagerFracture();

	virtual void execute();
	virtual void remove_links(CObject* object) { inherited::remove_links(object); }
};
