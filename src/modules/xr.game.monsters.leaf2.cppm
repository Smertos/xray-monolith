module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters.leaf2;
import std.compat;
export import xr.cdb;
export import xr.cdb4;
export import xr.engine10;
export import xr.engine2;
export import xr.engine5;
export import xr.game.base22;
export import xr.game.base24;
export import xr.game.base29;
export import xr.game.base3;
export import xr.game.base31;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.common10;
export import xr.game.common8;
export import xr.game.main;
export import xr.game.main5;
export import xr.game.monsters;
export import xr.game.monsters.leaf;
export import xr.game.monsters2;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/scanning_ability_inline.h"
#include "xrGame/ai/monsters/burer/burer.h"
#include "xrGame/ai/monsters/burer/burer_state_manager.h"
#include "xrGame/ai/monsters/burer/burer_fast_gravi.h"
#include "xrGame/ai/monsters/control_run_attack.h"
#include "xrGame/ai/monsters/control_threaten.h"
#include "xrGame/ai/monsters/control_critical_wound.h"
#include "xrGame/ai/monsters/cat/cat.h"
#include "xrGame/ai/monsters/cat/cat_state_manager.h"
#include "xrGame/ai/monsters/chimera/chimera.h"
#include "xrGame/ai/monsters/chimera/chimera_state_manager.h"
}
