///////////////////////////////////////////////////////////////
// Medkit.cpp
// Medkit - аптечка, повышающая здоровье
///////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base41;
import xr.physics2;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"

#include "medkit.h"
#include "../xrPhysics/PhysicsShell.h"
#endif

CMedkit::CMedkit()
{
}

CMedkit::~CMedkit()
{
}
