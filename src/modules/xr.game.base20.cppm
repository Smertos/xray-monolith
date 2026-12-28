module;
#include "xrModules.h"
export module xr.game.base20;
import std.compat;
export import xr.engine24;
export import xr.engine3;
export import xr.game.base14;
export import xr.game.base19;
export import xr.game.base2;
import xr.core;
export extern "C++"
{
#include "xrGame/game_sv_event_queue.h"
#include "xrGame/xrServer_updates_compressor.h"
#include "xrGame/vertex_manager_fixed.h"
#include "xrGame/vertex_manager_fixed_inline.h"
#include "xrGame/vertex_manager_hash_fixed.h"
#include "xrGame/vertex_manager_hash_fixed_inline.h"
#include "xrGame/path_manager_generic_inline.h"
#include "xrGame/path_manager_params_game_vertex.h"
#include "xrGame/level_graph.h"
#include "xrGame/level_graph_inline.h"
#include "xrGame/level_graph_vertex_inline.h"
}
