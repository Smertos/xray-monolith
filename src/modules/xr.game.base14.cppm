module;
#include "xrModules.h"
export module xr.game.base14;
import std.compat;
export import xr.engine24;
export import xr.game.base13;
export import xr.game.base18;
export import xr.game.base2;
export import xr.game.base5;
export import xr.game.base9;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/game_graph_space.h"
#include "xrGame/alife_smart_terrain_task.h"
#include "xrGame/game_level_cross_table.h"
#include "xrGame/game_level_cross_table_inline.h"
#include "xrGame/game_graph.h"
#include "xrGame/game_graph_inline.h"
#include "xrGame/vertex_path.h"
#include "xrGame/vertex_path_inline.h"
#include "xrGame/data_storage_constructor.h"
#include "xrGame/builder_allocator_constructor.h"
#include "xrGame/builder_allocator_constructor_inline.h"
#include "xrGame/manager_builder_allocator_constructor.h"
#include "xrGame/manager_builder_allocator_constructor_inline.h"
#include "xrGame/dijkstra.h"
#include "xrGame/dijkstra_inline.h"
#include "xrGame/a_star.h"
#include "xrGame/a_star_inline.h"
#include "xrGame/edge_path.h"
#include "xrGame/edge_path_inline.h"
#include "xrGame/data_storage_single_linked_list.h"
#include "xrGame/data_storage_single_linked_list_inline.h"
#include "xrGame/data_storage_double_linked_list.h"
#include "xrGame/data_storage_double_linked_list_inline.h"
#include "xrGame/data_storage_bucket_list.h"
#include "xrGame/data_storage_bucket_list_inline.h"
#include "xrGame/data_storage_binary_heap.h"
#include "xrGame/data_storage_binary_heap_inline.h"
#include "xrGame/level_graph_space.h"
#include "xrGame/patrol_point.h"
#include "xrGame/encyclopedia_article_defs.h"
#include "xrGame/game_news.h"
}
