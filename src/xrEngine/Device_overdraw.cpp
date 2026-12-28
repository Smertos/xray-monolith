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

void CRenderDevice::overdrawBegin()
{
	VERIFY(0);
	m_pRender->overdrawBegin();
}

void CRenderDevice::overdrawEnd()
{
	VERIFY(0);
	m_pRender->overdrawEnd();
}
