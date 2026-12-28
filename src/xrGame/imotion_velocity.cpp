#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.ik2;
import xr.physics2;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "imotion_velocity.h"

#include "../xrPhysics/PhysicsShell.h"
#endif

void imotion_velocity::state_start()
{
	VERIFY(shell);
	inherited::state_start();
	if (!is_enabled())
		return;
	shell->set_ApplyByGravity(false);

	//s->set_DynamicLimits(default_l_limit,default_w_limit * 5.f);
	//s->set_DynamicScales(1,1);
	//s->SetAirResistance(0,0);
}

void imotion_velocity::state_end()
{
	VERIFY(shell);
	inherited::state_end();
	shell->AnimToVelocityState(Device.fTimeDelta, default_l_limit * 10, default_w_limit * 10);
	shell->set_ApplyByGravity(true);
}

void imotion_velocity::collide()
{
}

void imotion_velocity::move_update()
{
	VERIFY(shell);
	if (!shell->AnimToVelocityState(Device.fTimeDelta, 2 * default_l_limit, 10.f * default_w_limit))
		flags.set(fl_switch_dm_toragdoll, TRUE);
	Fmatrix sv;
	sv.set(shell->mXFORM);
	shell->InterpolateGlobalTransform(&shell->mXFORM);
	shell->mXFORM.set(sv);
}
