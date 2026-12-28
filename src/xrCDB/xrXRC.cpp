// xrXRC.cpp: implementation of the xrXRC class.
//
//////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include <fast_dynamic_cast/fast_dynamic_cast.hpp>
#include "xrModules.h"
import std.compat;
import xr.cdb2;
import xr.cdb3;
import xr.core;
#endif

#ifndef XR_MODULES
#include "stdafx.h"
#include "xrXRC.h"
#endif

XRCDB_API xrXRC XRC;

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
#ifdef	DEBUG
CStatTimer	_clRAY;								// total: ray-testing
CStatTimer	_clBOX;								// total: box query
CStatTimer	_clFRUSTUM;							// total: frustum query
CStatTimer	*cdb_clRAY		= &_clRAY;				// total: ray-testing
CStatTimer	*cdb_clBOX		= &_clBOX;				// total: box query
CStatTimer	*cdb_clFRUSTUM	= &_clFRUSTUM;			// total: frustum query
#endif

xrXRC::xrXRC()
{
}

xrXRC::~xrXRC()
{
}
