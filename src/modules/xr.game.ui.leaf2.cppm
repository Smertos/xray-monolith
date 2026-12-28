module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.ui.leaf2;
import std.compat;
export import xr.engine18;
export import xr.engine24;
export import xr.engine9;
export import xr.game.base10;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base28;
export import xr.game.base41;
export import xr.game.common4;
export import xr.game.common5;
export import xr.game.ui8;
export import xr.xmlparser;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIVotingCategory.h"
#include "xrGame/ui/UIKickPlayer.h"
#include "xrGame/ui/UIChangeMap.h"
#include "xrGame/ui/UICellItemFactory.h"
#include "xrGame/ui/UICellCustomItems.h"
#include "xrGame/ui/UIChatWnd.h"
#include "xrGame/ui/UIDemoPlayControl.h"
#include "xrGame/ui/UILogsWnd.h"
}
