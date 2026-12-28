module;
#include "xrModules.h"
export module xr.game.ui;
import std.compat;
export import xr.game.base13;
export import xr.game.common5;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIBuyWndShared.h"
#include "xrGame/ui/Restrictions.h"
#include "xrGame/ui/UIBuyWndBase.h"
}
