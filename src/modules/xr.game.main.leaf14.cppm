module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf14;
import std.compat;
export import xr.cdb;
export import xr.engine3;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base24;
export import xr.game.base29;
export import xr.game.base3;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.main;
export import xr.game.main29;
export import xr.game.main32;
import xr.core;
export extern "C++"
{
#include "xrGame/agent_memory_manager.h"
#include "xrGame/agent_memory_manager_inline.h"
#include "xrGame/ai/crow/ai_crow.h"
#include "xrGame/script_property_evaluator_wrapper_inline.h"
#include "xrGame/agent_manager_properties_inline.h"
#include "xrGame/ai/ai_monsters_misc.h"
#include "xrGame/script_light.h"
}
