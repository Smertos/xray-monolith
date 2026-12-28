#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.physics10;
import xr.physics11;
import xr.physics7;
import xr.physics8;
#endif
#ifndef XR_MODULES
#include "stdafx.h"

#include "GeometryBits.h"

#include "PHWorld.h"
#include "Geometry.h"
#endif

enum geom_category
{
	gct_static = 1 << 0,
	gct_dynamic = 1 << 1
};


void CPHGeometryBits::init_geom(CODEGeom& g)
{
}

void CPHGeometryBits::init_geom(CPHMesh& g)
{
	dGeomSetCategoryBits(g.GetGeom(), gct_static);
}

void CPHGeometryBits::set_ignore_static(CODEGeom& g)
{
	dGeomSetCollideBits(g.geometry_transform(), dGeomGetCollideBits(g.geometry_transform()) & ~gct_static);
}
