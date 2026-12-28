module;
#include "xrModules.h"
export module xr.cdb4;
import std.compat;
export import xr.cdb;
export import xr.cdb2;
export import xr.engine2;
export import xr.engine5;
import xr.core;
export extern "C++"
{
#include "xrEngine/xr_object_list.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
}
