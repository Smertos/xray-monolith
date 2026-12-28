module;
#include "xrModules.h"
#include "macros/lua.h"
export module xr.game.main53;
import std.compat;
export import xr.cdb;
export import xr.engine5;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base5;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/fs_registrator.h"
#include "xrGame/console_registrator.h"
#include "xrGame/client_spawn_manager.h"
#include "xrGame/client_spawn_manager_inline.h"
#include "xrGame/level_sounds.h"
}
