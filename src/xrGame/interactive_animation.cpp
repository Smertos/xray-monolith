#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine16;
import xr.engine7;
import xr.game.base16;
import xr.physics2;
import xr.r55;
#endif
#ifndef XR_MODULES
#include	"StdAfx.h"
#endif

#include	"interactive_animation.h"

#ifndef XR_MODULES
#include	"../xrPhysics/PhysicsShell.h"
#include	"../xrPhysics/ExtendedGeom.h"
#include	"../xrPhysics/MathUtils.h"
#endif
//#include	"phobject.h"

#ifndef XR_MODULES
#include	"../Include/xrRender/KinematicsAnimated.h"
#endif


interactive_animation::interactive_animation(CPhysicsShellHolder* O, CBlend* b) :
	physics_shell_animated(O, false), blend(b)
{
}

interactive_animation::~interactive_animation()
{
}

static float collide_depth = 0;

bool interactive_animation::collide()
{
	collide_depth = 0;
	physics_shell->CollideAll();
	if (collide_depth > 0.05)
		return true;
	return false;
}

bool interactive_animation::update(const Fmatrix& xrorm)
{
	if (!blend)
		return false;
	if (!inherited::update(xrorm))
		return false;

	if (blend->playing && collide())
	{
		if (blend->Callback)
			blend->Callback(blend);
		blend->blendPower *= 0.5f;
		blend->playing = FALSE;
	}
	if (!blend->playing)
	{
		blend = 0;
		return false;
	}
	return true;
}

void interactive_animation::contact_callback(bool& do_colide, bool bo1, dContact& c, SGameMtl* /*material_1*/,
                                             SGameMtl* /*material_2*/)
{
	dxGeomUserData *gd1 = NULL, *gd2 = NULL;
	get_user_data(gd1, gd2, bo1, c.geom);
	VERIFY(gd1);
	if (gd2 && gd2->ph_ref_object == gd1->ph_ref_object)
		return;
	save_max(collide_depth, c.geom.depth);
	//if(gd1&&gd2&&(CPhysicsShellHolder*)gd1->callback_data==gd2->ph_ref_object)	
	//																			do_colide=false;
}

void interactive_animation::create_shell(CPhysicsShellHolder* O)
{
	inherited::create_shell(O);
	physics_shell->add_ObjectContactCallback(contact_callback);
}
