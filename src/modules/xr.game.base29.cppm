module;
#include "xrModules.h"
export module xr.game.base29;
import std.compat;
export import xr.game.base2;
export import xr.game.base4;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/script_entity_space.h"
#include "xrServerEntities/ai_sounds.h"
#include "xrGame/visual_memory_params.h"
#include "xrGame/memory_space.h"
}
