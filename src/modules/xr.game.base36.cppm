module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.game.base36;
import std.compat;
export import xr.cdb;
export import xr.engine15;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base2;
export import xr.game.base3;
export import xr.game.base5;
export import xr.game.common;
import xr.core;
export extern "C++"
{
#include "xrGame/space_restrictor.h"
#include "xrGame/space_restrictor_inline.h"
#include "xrGame/CustomZone.h"
#include "xrGame/MosquitoBald.h"
#include "xrGame/TorridZone.h"
}
