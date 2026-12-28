#ifdef XR_MODULES
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.physics11;
import xr.physics4;
#endif
#ifndef XR_MODULES
#include "stdafx.h"

#include "physics_scripted.h"
#endif

cphysics_scripted::~cphysics_scripted()
{
	xr_delete(m_game_scripted);
}

void cphysics_scripted::set(iphysics_game_scripted* g)
{
	R_ASSERT(g);
	R_ASSERT(!m_game_scripted);
	R_ASSERT(&(g->iphysics_impl()) == this) ;
	m_game_scripted = g;
}
