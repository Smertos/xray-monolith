#ifdef XR_MODULES
#include "xrModules.h"
import std.compat;
import xr.core;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

void __stdcall xrMemFill_x86(void* dest, int value, u32 count)
{
	memset(dest, int(value), count);
}
