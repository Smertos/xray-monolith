module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.base34;
import std.compat;
export import xr.game.base14;
export import xr.game.base16;
export import xr.game.base20;
export import xr.game.base33;
export import xr.game.base7;
import xr.core;
export extern "C++"
{
#include "xrGame/DelayedActionFuse.h"
#include "xrGame/patrol_path.h"
#include "xrGame/patrol_path_inline.h"
#include "xrGame/patrol_path_manager_space.h"
}
