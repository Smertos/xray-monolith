module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.ui13;
import std.compat;
export import xr.game.base;
export import xr.game.base10;
export import xr.game.base2;
export import xr.game.base24;
export import xr.game.base26;
export import xr.game.main18;
export import xr.game.ui10;
export import xr.xmlparser;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/ui/UIMainIngameWnd.h"
#include "xrGame/ui/UIMessagesWindow.h"
#include "xrGame/ui/UIMapList.h"
}
