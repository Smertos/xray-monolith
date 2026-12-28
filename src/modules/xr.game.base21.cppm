module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.base21;
import std.compat;
export import xr.cdb4;
export import xr.core;
export import xr.engine2;
export import xr.engine24;
export import xr.engine3;
export import xr.game.base;
export import xr.game.base13;
export import xr.game.base14;
export import xr.game.base15;
export import xr.game.base16;
export import xr.game.base17;
export import xr.game.base18;
export import xr.game.base19;
export import xr.game.base2;
export import xr.game.base20;
export import xr.game.base4;
export import xr.game.base5;
export import xr.game.base8;
export import xr.game.base9;
export import xr.game.common;
export import xr.third.fastdelegate;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/ai_space_inline.h"
#include "xrGame/script_callback_ex.h"
#include "xrGame/mixed_delegate.h"
#include "xrGame/profile_data_types.h"
#include "xrGame/player_account.h"
#include "xrGame/game_base.h"
#include "xrGame/game_sv_item_respawner.h"
#include "xrGame/game_sv_base.h"
#include "xrGame/xrServer.h"
#include "xrGame/alife_smart_terrain_task_inline.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"
#include "xrServerEntities/xrServer_Objects_ALife_Items.h"
#include "xrGame/path_manager.h"
#include "xrGame/path_manager_game.h"
#include "xrGame/path_manager_game_inline.h"
#include "xrGame/path_manager_game_vertex.h"
#include "xrGame/path_manager_game_vertex_inline.h"
#include "xrGame/path_manager_game_level.h"
#include "xrGame/path_manager_game_level_inline.h"
#include "xrGame/path_manager_level.h"
#include "xrGame/path_manager_level_inline.h"
#include "xrGame/path_manager_level_flooder.h"
#include "xrGame/path_manager_level_flooder_inline.h"
#include "xrGame/path_manager_level_nearest_vertex.h"
#include "xrGame/path_manager_level_nearest_vertex_inline.h"
#include "xrGame/problem_solver.h"
#include "xrGame/path_manager_solver.h"
#include "xrGame/path_manager_solver_inline.h"
#include "xrGame/graph_engine.h"
#include "xrGame/graph_engine_inline.h"
#include "xrGame/problem_solver_inline.h"
#include "xrServerEntities/alife_movement_manager_holder.h"
#include "xrServerEntities/xrServer_Objects_ALife_Monsters.h"
#include "xrGame/alife_simulator_base.h"
#include "xrGame/alife_simulator_base_inline.h"
#include "xrGame/alife_combat_manager.h"
#include "xrGame/alife_communication_manager.h"
#include "xrGame/alife_interaction_manager.h"
#include "xrGame/alife_switch_manager.h"
#include "xrGame/alife_switch_manager_inline.h"
#include "xrGame/alife_surge_manager.h"
#include "xrGame/alife_surge_manager_inline.h"
#include "xrGame/alife_storage_manager.h"
#include "xrGame/alife_storage_manager_inline.h"
#include "xrGame/alife_update_manager.h"
#include "xrGame/alife_update_manager_inline.h"
#include "xrGame/alife_simulator.h"
#include "xrGame/alife_combat_manager_inline.h"
}
