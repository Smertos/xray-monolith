#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine2;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#ifndef XR_MODULES
#include "pure.h"
#endif

//ENGINE_API int __cdecl _REG_Compare(const void *e1, const void *e2)
//{
// _REG_INFO *p1 = (_REG_INFO *)e1;
// _REG_INFO *p2 = (_REG_INFO *)e2;
// return (p2->Prio - p1->Prio);
//}

DECLARE_RP(Frame);
DECLARE_RP(Render);
DECLARE_RP(AppActivate);
DECLARE_RP(AppDeactivate);
DECLARE_RP(AppStart);
DECLARE_RP(AppEnd);
DECLARE_RP(DeviceReset);
DECLARE_RP(ScreenResolutionChanged);
