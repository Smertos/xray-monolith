module;
#include "xrModules.h"
export module xr.game.main30;
import std.compat;
export import xr.game.base13;
export import xr.game.base37;
export import xr.game.base4;
export import xr.game.common;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/smart_cover_detail.h"
#include "xrGame/debug_make_final.hpp"
#include "xrGame/smart_cover_action.h"
#include "xrGame/smart_cover_action_inline.h"
#include "xrGame/stalker_decision_space.h"
}
