module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.base24;
import std.compat;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base15;
export import xr.game.base2;
export import xr.game.base22;
export import xr.game.base23;
export import xr.game.base25;
export import xr.game.base3;
export import xr.physics2;
import xr.core;
export extern "C++"
{
#include "xrGame/damage_manager.h"
#include "xrGame/EntityCondition.h"
#include "xrGame/Entity.h"
#include "xrGame/entity_alive.h"
#include "xrGame/entity_alive_inline.h"
#include "xrGame/damage_manager_inline.h"
}
