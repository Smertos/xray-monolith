module;
#include "xrModules.h"
export module xr.game.ui11;
import std.compat;
export import xr.engine18;
export import xr.game.base10;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIHelper.h"
#include "xrGame/ui/UIMessageBox.h"
}
