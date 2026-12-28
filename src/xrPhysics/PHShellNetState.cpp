#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.physics10;
import xr.physics11;
import xr.physics13;
import xr.physics2;
import xr.physics4;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#include "PhysicsShell.h"
#include "PHInterpolation.h"
#include "PHObject.h"
#include "PHWorld.h"
#include "PHShell.h"
#endif

void CPHShell::net_Import(NET_Packet& P)
{
	ELEMENT_I i = elements.begin(), e = elements.end();
	for (; i != e; ++i)
	{
		(*i)->net_Import(P);
	}
}

void CPHShell::net_Export(NET_Packet& P)
{
	ELEMENT_I i = elements.begin(), e = elements.end();
	for (; i != e; ++i)
	{
		(*i)->net_Export(P);
	}
}
