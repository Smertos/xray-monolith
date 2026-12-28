module;
#include "xrModules.h"
export module xr.game.main33;
import std.compat;
export import xr.core;
export import xr.engine2;
export import xr.engine5;
export extern "C++"
{
#include "xrGame/ai/monsters/ai_monster_squad_manager.h"
#include "xrGame/ai/monsters/ai_monster_squad_manager_inline.h"
#include "xrGame/ai/monsters/anomaly_detector.h"
#include "xrGame/ai/monsters/monster_home.h"
#include "xrGame/steering_behaviour.h"
#include "xrGame/ai/monsters/ai_monster_squad.h"
}
