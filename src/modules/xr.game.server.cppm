module;
#include "xrModules.h"
export module xr.game.server;
import std.compat;
export import xr.game.base14;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base4;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/alife_monster_brain.h"
#include "xrServerEntities/alife_monster_brain_inline.h"
#include "xrServerEntities/alife_human_brain.h"
#include "xrServerEntities/alife_human_brain_inline.h"
#include "xrGame/alife_monster_detail_path_manager.h"
#include "xrGame/alife_monster_detail_path_manager_inline.h"
}
