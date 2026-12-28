module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main.leaf30;
import std.compat;
export import xr.core;
export import xr.engine2;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base21;
export import xr.game.main15;
export import xr.game.main50;
export extern "C++"
{
#include "xrGame/trade.h"
#include "xrGame/trade_factors.h"
#include "xrGame/trade_factors_inline.h"
#include "xrGame/trade_factor_parameters.h"
#include "xrGame/trade_factor_parameters_inline.h"
#include "xrGame/trade_bool_parameters.h"
#include "xrGame/trade_bool_parameters_inline.h"
#include "xrGame/trade_action_parameters.h"
#include "xrGame/trade_action_parameters_inline.h"
#include "xrGame/trade_parameters.h"
#include "xrGame/trade_parameters_inline.h"
#include "xrGame/stats_submitter.h"
}
