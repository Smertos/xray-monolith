module;
#include "xrModules.h"
export module xr.engine12;
import std.compat;
export import xr.cdb;
export import xr.cdb2;
export import xr.engine15;
export import xr.engine2;
export import xr.engine5;
import xr.core;
export extern "C++"
{
#include "xrEngine/Feel_Sound.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/Feel_Vision.h"
}
