module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main64;
import std.compat;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base29;
import xr.core;
export extern "C++"
{
#include "xrGame/game_sv_single.h"
#include "xrServerEntities/script_process.h"
#include "xrServerEntities/script_process_inline.h"
#include "xrGame/hit_memory_manager.h"
}
