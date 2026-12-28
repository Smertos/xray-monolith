module;
#include "xrModules.h"
export module xr.game.ui5;
import std.compat;
export import xr.game.base10;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIHint.h"
}
