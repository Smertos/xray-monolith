module;
#include "xrModules.h"
export module xr.game.base18;
import std.compat;
export import xr.core;
export import xr.third.fastdelegate;
export extern "C++"
{
#include "xrNetServer/NET_Shared.h"
#include "xrNetServer/NET_Messages.h"
#include "xrNetServer/NET_Compressor.h"
#include "xrNetServer/NET_Common.h"
#include "xrNetServer/ip_filter.h"
#include "xrNetServer/NET_PlayersMonitor.h"
#include "xrNetServer/NET_Server.h"
#include "xrGame/string_table_defs.h"
#include "xrGame/operator_condition.h"
}
