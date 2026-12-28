#pragma once
#ifndef XR_MODULES
#include "../basemonster/base_monster.h"
#endif
#include "../controlled_entity.h"
#ifndef XR_MODULES
#include "../../../../xrServerEntities/script_export_space.h"
#endif

class CTushkano : public CBaseMonster,
                  public CControlledEntity<CTushkano>
{
	typedef CBaseMonster inherited;
	typedef CControlledEntity<CTushkano> CControlled;

public:
	CTushkano();
	virtual ~CTushkano();

	virtual void Load(LPCSTR section);
	virtual void CheckSpecParams(u32 spec_params);
	virtual LPCSTR get_monster_class_name() { return "tushkano"; }


DECLARE_SCRIPT_REGISTER_FUNCTION
};
