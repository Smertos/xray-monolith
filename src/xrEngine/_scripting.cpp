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

// Dima needs this because we have to exclude option /EHsc (exception handling) from the project
namespace boost
{
	// void throw_exception(const std::exception &A)
	// {
	// Debug.fatal(DEBUG_INFO,"Boost exception raised");
	// }
};
