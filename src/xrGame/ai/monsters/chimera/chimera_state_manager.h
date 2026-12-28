#pragma once
#ifndef XR_MODULES
#include "../monster_state_manager.h"
#endif

class CChimera;

class CStateManagerChimera : public CMonsterStateManager<CChimera>
{
private:
	typedef CMonsterStateManager<CChimera> inherited;

public:
	CStateManagerChimera(CChimera* obj);
	virtual ~CStateManagerChimera();

	virtual void execute();
	virtual void remove_links(CObject* object) { inherited::remove_links(object); }
};
