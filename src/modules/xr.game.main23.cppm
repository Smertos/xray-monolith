module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main23;
import std.compat;
export import xr.engine2;
export import xr.engine24;
export import xr.game.base13;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base5;
export import xr.game.base8;
export import xr.game.main50;
export import xr.game.main7;
export import xr.third.fastdelegate;
import xr.core;
export extern "C++"
{
#include "xrGame/atlas_submit_queue.h"
#include "xrGame/account_manager.h"
#include "xrGame/login_manager.h"
#include "xrGame/best_scores_store.h"
#include "xrGame/awards_store.h"
#include "xrGame/profile_store.h"
#include "xrGame/alife_human_object_handler.h"
#include "xrGame/alife_human_object_handler_inline.h"
#include "xrGame/actor_statistic_mgr.h"
}
