#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine6;
import xr.game.base16;
import xr.game.base25;
import xr.physics2;
import xr.r55;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "physics_shell_animated.h"

#include	"../xrPhysics/PhysicsShell.h"
#endif

//Hrust: fix volumetric fog
#ifndef XR_MODULES
#include "PhysicsShellHolder.h"

#include	"../Include/xrRender/Kinematics.h"
#endif

physics_shell_animated::physics_shell_animated(CPhysicsShellHolder* O, bool _update_velocity):
	update_velocity(_update_velocity)
{
	create_shell(O);
}

bool physics_shell_animated::update(const Fmatrix& xrorm)
{
	VERIFY(physics_shell);

	if (update_velocity)
		physics_shell->AnimToVelocityState(Device.fTimeDelta, default_l_limit * 10, default_w_limit * 10);

	physics_shell->mXFORM.set(xrorm);
	physics_shell->PKinematics()->CalculateBones();
	physics_shell->ToAnimBonesPositions(mh_unspecified);
	return true;
}

physics_shell_animated::~physics_shell_animated()
{
	destroy_physics_shell(physics_shell);
}

void physics_shell_animated::create_shell(CPhysicsShellHolder* O)
{
	physics_shell = P_build_Shell((IPhysicsShellHolder*)(O), true, (BONE_P_MAP*)0, true);
	physics_shell->ToAnimBonesPositions(mh_unspecified);
	physics_shell->DisableCollision();
	physics_shell->SetAnimated(true);
}
