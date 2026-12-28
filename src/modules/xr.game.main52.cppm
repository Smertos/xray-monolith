module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main52;
import std.compat;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base21;
export import xr.game.base41;
export import xr.game.main11;
export import xr.game.main12;
export import xr.game.main51;
import xr.core;
export extern "C++"
{
#include "xrGame/game_state_accumulator.h"
#include "xrGame/player_state_params.h"
#include "xrGame/player_team_win_score.h"
#include "xrGame/player_spot_params.h"
#include "xrGame/player_state_blitzkrieg.h"
#include "xrGame/player_state_multichampion.h"
#include "xrGame/player_state_mad.h"
#include "xrGame/player_state_achilles_heel.h"
#include "xrGame/faster_than_bullets_time.h"
#include "xrGame/harvest_time.h"
#include "xrGame/player_state_skewer.h"
#include "xrGame/double_shot_double_kill.h"
#include "xrGame/player_state_climber.h"
#include "xrGame/player_state_ammo_elapsed.h"
#include "xrGame/player_state_opener.h"
#include "xrGame/player_state_toughy.h"
#include "xrGame/invincible_fury.h"
#include "xrGame/sprinter_stopper.h"
#include "xrGame/player_state_marksman.h"
#include "xrGame/player_state_ambassador.h"
#include "xrGame/player_state_remembrance.h"
#include "xrGame/player_state_avenger.h"
#include "xrGame/player_state_cherub.h"
#include "xrGame/stalker_flair.h"
#include "xrGame/black_list.h"
#include "xrGame/silent_shots.h"
#include "xrGame/killer_victim_velocity_angle.h"
#include "xrGame/event_conditions_collection.h"
#include "xrGame/rewarding_state_events.h"
#include "xrGame/rewarding_events_handlers.h"
#include "xrGame/reward_event_handler.h"
#include "xrGame/best_scores_helper.h"
}
