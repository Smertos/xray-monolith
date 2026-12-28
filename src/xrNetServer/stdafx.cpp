// stdafx.cpp : source file that includes just the standard includes
// stdafx.obj will contain the pre-compiled type information
#ifdef XR_MODULES
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.game.main.leaf31;
#endif

#ifndef XR_MODULES
#include "stdafx.h"
#endif

#pragma comment(lib,	"xrCore"			)
#pragma comment(lib,	"dxguid.lib"			)
