module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf21;
import std.compat;
export import xr.cdb;
export import xr.cdb4;
export import xr.engine16;
export import xr.engine5;
export import xr.game.base16;
export import xr.game.base17;
export import xr.game.base2;
export import xr.game.base22;
export import xr.game.base3;
export import xr.game.base41;
export import xr.game.main69;
import xr.core;
export extern "C++"
{
#include "xrGame/raypick.h"
#include "xrGame/relation_registry.h"
#include "xrGame/relation_registry_inline.h"
}
