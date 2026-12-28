module;
#include "xrModules.h"
export module xr.game.ui2;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIOptionsManager.h"
#include "xrGame/ui/UIOptionsItem.h"
}
