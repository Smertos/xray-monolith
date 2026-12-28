module;
#include "xrModules.h"
export module xr.engine22;
import std.compat;
export import xr.engine.pure;
export import xr.engine2;
import xr.core;
export extern "C++"
{
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xrSASH.h"
#include "xrEngine/xr_ioc_cmd.h"
}
