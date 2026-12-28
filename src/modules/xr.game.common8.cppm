module;
#include "xrModules.h"
export module xr.game.common8;
import std.compat;
export import xr.cdb;
export import xr.engine10;
export import xr.engine2;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base24;
export import xr.game.base29;
export import xr.game.base37;
export import xr.game.base38;
export import xr.game.common9;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/ai_monster_defs.h"
#include "xrGame/ai/monsters/monster_enemy_memory.h"
#include "xrGame/ai/monsters/monster_corpse_memory.h"
#include "xrGame/ai/monsters/monster_sound_memory.h"
#include "xrGame/ai/monsters/monster_hit_memory.h"
#include "xrGame/ai/monsters/monster_enemy_manager.h"
#include "xrGame/ai/monsters/monster_corpse_manager.h"
#include "xrGame/ai/monsters/monster_event_manager_defs.h"
#include "xrGame/ai/monsters/monster_event_manager.h"
#include "xrGame/ai/monsters/melee_checker.h"
#include "xrGame/ai/monsters/melee_checker_inline.h"
#include "xrGame/ai/monsters/monster_morale.h"
#include "xrGame/ai/monsters/monster_morale_inline.h"
#include "xrGame/ai/monsters/control_com_defs.h"
#include "xrGame/ai/monsters/control_combase.h"
#include "xrGame/ai/monsters/control_animation.h"
#include "xrGame/ai/monsters/control_direction.h"
#include "xrGame/ai/monsters/control_path_builder.h"
#include "xrGame/ai/monsters/control_movement.h"
#include "xrGame/ai/monsters/control_manager.h"
#include "xrGame/ai/monsters/control_sequencer.h"
#include "xrGame/ai/monsters/ai_monster_utils.h"
#include "xrGame/ai/monsters/anim_triple.h"
#include "xrGame/ai/monsters/control_jump.h"
#include "xrGame/ai/monsters/control_rotation_jump.h"
#include "xrGame/ai/monsters/control_melee_jump.h"
#include "xrGame/ai/monsters/control_manager_custom.h"
#include "xrGame/ai/monsters/ai_monster_shared_data.h"
#include "xrGame/ai/monsters/monster_aura.h"
#include "xrGame/ai_debug_variables.h"
}
