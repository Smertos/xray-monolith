module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main74;
import std.compat;
export import xr.core;
export import xr.engine7;
export import xr.game.base19;
export import xr.game.base21;
export import xr.game.main24;
export import xr.game.main25;
export import xr.game.main30;
export extern "C++"
{
#include "xrGame/smart_cover_animation_planner.h"
#include "xrGame/smart_cover_animation_planner_inline.h"
#include "xrGame/smart_cover_animation_selector.h"
#include "xrGame/smart_cover_animation_selector_inline.h"
#include "xrGame/smart_cover_planner_target_selector.h"
#include "xrGame/smart_cover_planner_target_selector_inline.h"
#include "xrGame/smart_cover_planner_target_provider.h"
}
