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
