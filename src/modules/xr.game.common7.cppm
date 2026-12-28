module;
#include "xrModules.h"
export module xr.game.common7;
import std.compat;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/cover_point.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<CCoverPoint*, xalloc<CCoverPoint*>>;
}
#endif
