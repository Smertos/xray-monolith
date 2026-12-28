#pragma once

#ifndef XR_MODULES
#include "../basemonster/base_monster.h"
#endif
#include "../controlled_entity.h"
#ifndef XR_MODULES
#include "../../../../xrServerEntities/script_export_space.h"
#endif

class CAI_Boar : public CBaseMonster,
                 public CControlledEntity<CAI_Boar>
{
	typedef CBaseMonster inherited;
	typedef CControlledEntity<CAI_Boar> CControlled;

public:
	CAI_Boar();
	virtual ~CAI_Boar();

	virtual void Load(LPCSTR section);
	virtual BOOL net_Spawn(CSE_Abstract* DC);
	virtual void reinit();

	virtual void UpdateCL();

	virtual bool CanExecRotationJump() { return true; }
	virtual void CheckSpecParams(u32 spec_params);

	// look at enemy
	static void _BCL BoneCallback(CBoneInstance* B);

	float _velocity;
	float _cur_delta, _target_delta;
	bool look_at_enemy;

	virtual bool ability_can_drag() { return true; }

	virtual LPCSTR get_monster_class_name() { return "boar"; }

DECLARE_SCRIPT_REGISTER_FUNCTION
};
