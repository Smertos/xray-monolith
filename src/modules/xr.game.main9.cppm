module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main9;
import std.compat;
export import xr.engine10;
export import xr.game.base30;
export import xr.game.base41;
export import xr.game.main3;
import xr.core;
export extern "C++"
{
#include "xrGame/EffectorZoomInertion.h"
#include "xrGame/MPPlayersBag.h"
#include "xrGame/EffectorShot.h"
}
