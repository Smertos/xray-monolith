module;
#include "xrModules.h"
export module xr.game.base7;
import std.compat;
export import xr.game.base8;
export import xr.game.base9;
import xr.core;
export extern "C++"
{
#include "xrGame/graph_vertex.h"
#include "xrGame/graph_vertex_inline.h"
#include "xrGame/graph_edge.h"
#include "xrGame/graph_edge_inline.h"
#include "xrGame/graph_abstract.h"
#include "xrGame/graph_abstract_inline.h"
}
