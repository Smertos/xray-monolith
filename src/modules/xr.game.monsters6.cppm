module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
#define deg(x) (x * PI / 180)
export module xr.game.monsters6;
import std.compat;
export import xr.cdb4;
export import xr.core;
export import xr.engine2;
export import xr.engine24;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base14;
export import xr.game.base20;
export import xr.game.base21;
export import xr.game.base22;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base3;
export import xr.game.base31;
export import xr.game.base35;
export import xr.game.base38;
export import xr.game.base41;
export import xr.game.common7;
export import xr.game.common8;
export import xr.game.main;
export import xr.game.main33;
export import xr.game.main35;
export import xr.game.main36;
export import xr.game.main38;
export import xr.game.main39;
export import xr.game.main40;
export import xr.game.main41;
export import xr.game.main5;
export import xr.game.monsters.leaf;
export import xr.game.monsters.leaf5;
export import xr.game.monsters4;
export import xr.game.monsters5;
export import xr.game.server;
export import xr.physics2;
export extern "C++"
{
#include "xrGame/ai/monsters/snork/snork_state_manager.h"
#include "xrGame/ai/monsters/states/monster_state_rest.h"
#include "xrGame/ai/monsters/states/monster_state_rest_sleep.h"
#include "xrGame/ai/monsters/states/monster_state_rest_sleep_inline.h"
#include "xrGame/ai/monsters/states/monster_state_rest_walk_graph.h"
#include "xrGame/ai/monsters/states/monster_state_rest_walk_graph_inline.h"
#include "xrGame/ai/monsters/states/monster_state_rest_idle.h"
#include "xrGame/ai/monsters/states/state_data.h"
#include "xrGame/ai/monsters/states/state_move_to_point.h"
#include "xrGame/ai/monsters/states/state_move_to_point_inline.h"
#include "xrGame/ai/monsters/states/state_look_point.h"
#include "xrGame/ai/monsters/states/state_look_point_inline.h"
#include "xrGame/ai/monsters/states/state_custom_action.h"
#include "xrGame/ai/monsters/states/state_custom_action_inline.h"
#include "xrGame/ai/monsters/states/monster_state_rest_idle_inline.h"
#include "xrGame/ai/monsters/states/monster_state_rest_fun.h"
#include "xrGame/ai/monsters/states/monster_state_rest_fun_inline.h"
#include "xrGame/ai/monsters/states/monster_state_squad_rest.h"
#include "xrGame/ai/monsters/states/monster_state_squad_rest_inline.h"
#include "xrGame/ai/monsters/states/monster_state_squad_rest_follow.h"
#include "xrGame/ai/monsters/states/monster_state_squad_rest_follow_inline.h"
#include "xrGame/ai/monsters/states/state_move_to_restrictor.h"
#include "xrGame/ai/monsters/states/state_move_to_restrictor_inline.h"
#include "xrGame/ai/monsters/states/monster_state_home_point_rest.h"
#include "xrGame/ai/monsters/states/monster_state_home_point_rest_inline.h"
#include "xrGame/ai/monsters/states/monster_state_smart_terrain_task.h"
#include "xrGame/ai/monsters/states/monster_state_smart_terrain_task_graph_walk.h"
#include "xrGame/ai/monsters/states/monster_state_smart_terrain_task_graph_walk_inline.h"
#include "xrGame/ai/monsters/states/monster_state_smart_terrain_task_inline.h"
#include "xrGame/ai/monsters/states/monster_state_rest_inline.h"
#include "xrGame/ai/monsters/states/monster_state_attack.h"
#include "xrGame/ai/monsters/states/monster_state_attack_melee.h"
#include "xrGame/ai/monsters/states/monster_state_attack_melee_inline.h"
#include "xrGame/ai/monsters/states/monster_state_attack_run.h"
#include "xrGame/ai/monsters/states/monster_state_attack_run_inline.h"
#include "xrGame/ai/monsters/states/monster_state_attack_run_attack.h"
#include "xrGame/ai/monsters/states/monster_state_attack_run_attack_inline.h"
#include "xrGame/ai/monsters/states/monster_state_attack_on_run.h"
#include "xrGame/ai/monsters/states/monster_state_attack_on_run_inline.h"
#include "xrGame/ai/monsters/states/state_hide_from_point.h"
#include "xrGame/ai/monsters/states/state_hide_from_point_inline.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_run.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_run_inline.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_angry.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_angry_inline.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_walk.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_walk_inline.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_look.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_look_inline.h"
#include "xrGame/ai/monsters/states/monster_state_find_enemy_inline.h"
#include "xrGame/ai/monsters/states/monster_state_steal.h"
#include "xrGame/ai/monsters/states/monster_state_steal_inline.h"
#include "xrGame/ai/monsters/states/monster_state_attack_camp.h"
#include "xrGame/ai/monsters/states/monster_state_attack_camp_stealout.h"
#include "xrGame/ai/monsters/states/monster_state_attack_camp_stealout_inline.h"
#include "xrGame/ai/monsters/states/monster_state_attack_camp_inline.h"
#include "xrGame/ai/monsters/states/monster_state_home_point_attack.h"
#include "xrGame/ai/monsters/states/monster_state_home_point_attack_inline.h"
#include "xrGame/ai/monsters/states/monster_state_attack_inline.h"
#include "xrGame/ai/monsters/states/monster_state_panic.h"
#include "xrGame/ai/monsters/states/state_look_unprotected_area.h"
#include "xrGame/ai/monsters/states/state_look_unprotected_area_inline.h"
#include "xrGame/ai/monsters/states/monster_state_panic_run.h"
#include "xrGame/ai/monsters/states/monster_state_panic_run_inline.h"
#include "xrGame/ai/monsters/states/monster_state_panic_inline.h"
#include "xrGame/ai/monsters/states/monster_state_eat.h"
#include "xrGame/ai/monsters/states/monster_state_eat_eat.h"
#include "xrGame/ai/monsters/states/monster_state_eat_eat_inline.h"
#include "xrGame/ai/monsters/states/monster_state_eat_drag.h"
#include "xrGame/ai/monsters/states/monster_state_eat_drag_inline.h"
#include "xrGame/ai/monsters/states/monster_state_eat_inline.h"
#include "xrGame/ai/monsters/states/monster_state_hear_int_sound.h"
#include "xrGame/ai/monsters/states/state_custom_action_look.h"
#include "xrGame/ai/monsters/states/state_custom_action_look_inline.h"
#include "xrGame/ai/monsters/states/monster_state_hear_int_sound_inline.h"
#include "xrGame/ai/monsters/states/monster_state_hear_danger_sound.h"
#include "xrGame/ai/monsters/states/monster_state_home_point_danger.h"
#include "xrGame/ai/monsters/states/monster_state_home_point_danger_inline.h"
#include "xrGame/ai/monsters/states/monster_state_hear_danger_sound_inline.h"
#include "xrGame/ai/monsters/states/monster_state_hitted.h"
#include "xrGame/ai/monsters/states/monster_state_hitted_hide.h"
#include "xrGame/ai/monsters/states/monster_state_hitted_hide_inline.h"
#include "xrGame/ai/monsters/states/monster_state_hitted_moveout.h"
#include "xrGame/ai/monsters/states/monster_state_hitted_moveout_inline.h"
#include "xrGame/ai/monsters/states/monster_state_hitted_inline.h"
#include "xrGame/ai/monsters/states/state_test_state.h"
#include "xrGame/ai/monsters/states/state_test_state_inline.h"
#include "xrGame/ai/monsters/pseudogigant/pseudogigant_state_manager.h"
#include "xrGame/ai/monsters/states/monster_state_controlled.h"
#include "xrGame/ai/monsters/states/monster_state_controlled_attack.h"
}
