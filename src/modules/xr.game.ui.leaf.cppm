module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.ui.leaf;
import std.compat;
export import xr.engine2;
export import xr.engine23;
export import xr.engine8;
export import xr.game.base10;
export import xr.game.base11;
export import xr.game.base21;
export import xr.game.common4;
export import xr.game.ui4;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIAnimatedStatic.h"
#include "xrGame/ui/UIAchievements.h"
#include "xrGame/ui/UIRankingsCoC.h"
#include "xrGame/ui/UIRankingWnd.h"
#include "xrGame/ui/UIListBoxItemMsgChain.h"
#include "xrGame/ui/ServerList.h"
#include "xrGame/ui/TeamInfo.h"
#include "xrGame/ui/UIKeyBinding.h"
}
