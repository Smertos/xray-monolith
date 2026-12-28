module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.base38;
import std.compat;
export import xr.cdb;
export import xr.engine12;
export import xr.engine15;
export import xr.engine2;
export import xr.engine20;
export import xr.engine24;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base13;
export import xr.game.base14;
export import xr.game.base15;
export import xr.game.base19;
export import xr.game.base20;
export import xr.game.base21;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base29;
export import xr.game.base3;
export import xr.game.base35;
export import xr.game.base37;
export import xr.game.base4;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/step_manager_defs.h"
#include "xrGame/step_manager.h"
#include "xrGame/restricted_object_inline.h"
#include "xrGame/abstract_location_selector.h"
#include "xrGame/location_manager.h"
#include "xrGame/location_manager_inline.h"
#include "xrGame/game_location_selector.h"
#include "xrGame/game_location_selector_inline.h"
#include "xrGame/CustomMonster.h"
#include "xrGame/CustomMonster_inline.h"
#include "xrGame/movement_manager.h"
#include "xrGame/sound_player.h"
}
