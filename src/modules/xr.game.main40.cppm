module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include <malloc.h>
export module xr.game.main40;
import std.compat;
export import xr.engine3;
export import xr.game.base2;
export import xr.game.base21;
import xr.core;
export extern "C++"
{
#include "xrGame/alife_object_registry.h"
#include "xrGame/alife_object_registry_inline.h"
}
