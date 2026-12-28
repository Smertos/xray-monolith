module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.game.monsters;
import std.compat;
export import xr.cdb;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base3;
export import xr.game.base36;
export import xr.physics3;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/telekinetic_object.h"
#include "xrGame/ai/monsters/telekinesis.h"
#include "xrGame/ai/monsters/energy_holder.h"
#include "xrGame/GraviZone.h"
}
