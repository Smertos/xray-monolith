module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main62;
import std.compat;
export import xr.engine18;
export import xr.engine2;
export import xr.engine5;
export import xr.engine8;
export import xr.game.base10;
export import xr.game.base17;
export import xr.game.base21;
export import xr.game.base24;
export import xr.game.base28;
export import xr.game.base32;
export import xr.game.base41;
export import xr.game.common5;
export import xr.game.main18;
export import xr.game.main61;
export import xr.game.ui;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIStatsIcon.h"
#include "xrGame/game_cl_deathmatch.h"
#include "xrGame/game_cl_teamdeathmatch.h"
#include "xrGame/game_cl_artefacthunt.h"
#include "xrGame/inventory_item_impl.h"
#include "xrGame/ui/ChangeWeatherDialog.hpp"
}
