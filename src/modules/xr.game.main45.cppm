module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main45;
import std.compat;
export import xr.engine24;
export import xr.engine3;
export import xr.game.base14;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base9;
import xr.core;
export extern "C++"
{
#include "xrGame/safe_map_iterator.h"
#include "xrGame/safe_map_iterator_inline.h"
#include "xrGame/alife_level_registry.h"
#include "xrGame/alife_level_registry_inline.h"
#include "xrGame/alife_graph_registry.h"
#include "xrGame/alife_graph_registry_inline.h"
#include "xrGame/alife_schedule_registry.h"
#include "xrGame/alife_schedule_registry_inline.h"
#include "xrServerEntities/xrServer_Objects_ALife_All.h"
}
