module;
#include "xrModules.h"
export module xr.engine14;
import std.compat;
export import xr.engine10;
export import xr.engine2;
import xr.core;
export extern "C++"
{
#include "xrEngine/FreezeDetector.h"
#include "xrEngine/MonitorList.h"
#include "xrEngine/envelope.h"
#include "xrGame/PostprocessAnimator.h"
#include "xrEngine/FDemoRecord.h"
}
