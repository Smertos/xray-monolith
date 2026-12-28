module;
#include "xrModules.h"
export module xr.cdb;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrCDB/xrCDB.h"
#include "xrSound/Sound.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<ref_sound, xalloc<ref_sound>>;
}
#endif
