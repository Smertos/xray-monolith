module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.game.base3;
import std.compat;
export import xr.engine5;
export import xr.game.base2;
export import xr.game.base4;
export import xr.game.base5;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/UsableScriptObject.h"
#include "xrGame/script_binder.h"
#include "xrGame/script_binder_inline.h"
#include "xrGame/Hit.h"
#include "xrGame/game_object_space.h"
#include "xrGame/GameObject.h"
#include "xrGame/script_binder_object.h"
}
