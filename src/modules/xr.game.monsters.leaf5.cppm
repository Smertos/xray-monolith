module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters.leaf5;
import std.compat;
export import xr.game.base24;
export import xr.game.base5;
export import xr.game.common10;
export import xr.game.common8;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/snork/snork.h"
#include "xrGame/debug_text_tree.h"
#include "xrPhysics/IPHCapture.h"
}
