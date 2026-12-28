module;
#include "xrModules.h"
export module xr.game.base17;
import std.compat;
export import xr.engine24;
export import xr.engine3;
export import xr.game.base15;
export import xr.game.base2;
export import xr.game.base9;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/game_base_space.h"
#include "xrGame/pda_space.h"
#include "xrServerEntities/character_info_defs.h"
#include "xrServerEntities/inventory_space.h"
#include "xrServerEntities/xrServer_Objects.h"
#include "xrGame/PdaMsg.h"
#include "xrGame/relation_registry_defs.h"
}
