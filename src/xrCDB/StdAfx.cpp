// stdafx.cpp : source file that includes just the standard includes
//	xrCDB.pch will be the pre-compiled header
//	stdafx.obj will contain the pre-compiled type information
#ifdef XR_MODULES
#include <fast_dynamic_cast/fast_dynamic_cast.hpp>
#include "xrModules.h"
import std.compat;
import xr.cdb3;
import xr.core;
#endif

#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#pragma comment(lib,"xrCore.lib")

#pragma comment(lib,"xrApi.lib")

#pragma comment(lib,"winmm.lib")

// TODO: reference any additional headers you need in STDAFX.H
// and not in this file
