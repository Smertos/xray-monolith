module;
#include "xrModules.h"
export module xr.engine15;
import std.compat;
export import xr.cdb4;
export import xr.engine2;
export import xr.engine5;
import xr.core;
export extern "C++"
{
#include "xrEngine/pure_relcase.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/StatGraph.h"
#include "xrGame/GlobalFeelTouch.hpp"
#include "xrGame/Level_network_map_sync.h"
}
