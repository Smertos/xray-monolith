#ifdef XR_MODULES
#include "xrModules.h"
import std.compat;
import xr.core;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#include "ScopeLock.hpp"
#include "Lock.hpp"
#include "xrDebug.h"
#endif

ScopeLock::ScopeLock(Lock* SyncObject) : syncObject(SyncObject)
{
	R_ASSERT(syncObject);
	syncObject->Enter();
}

ScopeLock::~ScopeLock()
{
	syncObject->Leave();
}