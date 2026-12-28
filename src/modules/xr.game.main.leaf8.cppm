module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/ode.h"
export module xr.game.main.leaf8;
import std.compat;
export import xr.cdb;
export import xr.engine17;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base32;
export import xr.game.base36;
export import xr.game.base5;
export import xr.game.monsters;
import xr.core;
export extern "C++"
{
#include "xrGame/script_render_device.h"
#include "xrGame/PhraseDialog_script.h"
#include "xrGame/TeleWhirlwind.h"
#include "xrGame/Mincer.h"
#include "xrGame/RadioactiveZone.h"
#include "xrGame/NoGravityZone.h"
}
