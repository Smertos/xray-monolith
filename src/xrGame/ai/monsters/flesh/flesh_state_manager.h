#pragma once
#ifndef XR_MODULES
#include "../monster_state_manager.h"
#endif

class CAI_Flesh;

class CStateManagerFlesh : public CMonsterStateManager<CAI_Flesh>
{
	typedef CMonsterStateManager<CAI_Flesh> inherited;

public:

	CStateManagerFlesh(CAI_Flesh* monster);
	virtual void execute();
	virtual void remove_links(CObject* object) { inherited::remove_links(object); }
};
