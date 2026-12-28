#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.r56;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5StatsRender.h"
#endif

void R5StatsRender::Copy(IStatsRender&) {}
void R5StatsRender::OutData1(CGameFont&) {}
void R5StatsRender::OutData2(CGameFont&) {}
void R5StatsRender::OutData3(CGameFont&) {}
void R5StatsRender::OutData4(CGameFont&) {}
void R5StatsRender::GuardVerts(CGameFont&) {}
void R5StatsRender::GuardDrawCalls(CGameFont&) {}
void R5StatsRender::SetDrawParams(IRenderDeviceRender*) {}
