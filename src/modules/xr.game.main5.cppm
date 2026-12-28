module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main5;
import std.compat;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base15;
export import xr.game.base2;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base3;
export import xr.game.base32;
export import xr.game.base33;
export import xr.game.main4;
export import xr.physics2;
import xr.core;
export extern "C++"
{
#include "xrGame/CharacterPhysicsSupport.h"
}
