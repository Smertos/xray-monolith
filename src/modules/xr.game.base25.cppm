module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/ode.h"
export module xr.game.base25;
import std.compat;
export import xr.cdb;
export import xr.engine16;
export import xr.engine2;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.game.base15;
export import xr.game.base3;
export import xr.physics2;
import xr.core;
export extern "C++"
{
#include "xrGame/PhysicsShellHolder.h"
#include "xrGame/PHSoundPlayer.h"
}
