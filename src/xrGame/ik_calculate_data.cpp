#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.ik2;
import xr.game.main.leaf6;
#endif
#ifndef XR_MODULES
#include	"StdAfx.h"

#include	"ik_calculate_data.h"

#include	"ik/IKLimb.h"
#endif

SCalculateData::SCalculateData(CIKLimb& l, const Fmatrix& o):
	state(),
	m_limb(&l),
	m_obj(&o),
	cl_shift(Fvector().set(0, 0, 0)),
	m_angles(0),
	apply(false),
	do_collide(false),
	l(0.0f),
	a(0.0f)
{
}
