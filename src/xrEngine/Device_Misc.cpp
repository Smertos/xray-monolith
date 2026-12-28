#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif

//#include "dxerr8.h"

// *****************************************************************************************
// Error handling

//----------------------------- FLAGS
static struct _DF
{
	LPCSTR name;
	u32 mask;
} DF[] =
{
	{"rsClearBB", rsClearBB},
	{"rsVSync", rsVSync},
	{"rsWireframe", rsWireframe},
	{NULL, 0}
};

void CRenderDevice::DumpFlags()
{
	Log("- Dumping device flags");
	_DF* p = DF;
	while (p->name)
	{
		Msg("* %20s %s", p->name, psDeviceFlags.test(p->mask) ? "on" : "off");
		p++;
	}
}
