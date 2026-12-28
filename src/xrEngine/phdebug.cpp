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

#include "IPHdebug.h"

IPhDebugRender* ph_debug_render = 0;
