module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.base39;
import std.compat;
export import xr.engine5;
export import xr.game.base21;
export import xr.game.base24;
export import xr.game.base30;
export import xr.game.base32;
export import xr.game.base38;
import xr.core;
export extern "C++"
{
#include "xrGame/inventory_owner_inline.h"
#include "xrGame/enemy_manager.h"
#include "xrGame/enemy_manager_inline.h"
#include "xrGame/stalker_animation_names.h"
}
