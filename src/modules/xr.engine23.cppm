module;
#include "xrModules.h"
export module xr.engine23;
import std.compat;
export import xr.engine18;
export import xr.game.base10;
export import xr.game.base5;
export import xr.game.ui2;
import xr.core;
export extern "C++"
{
#include "xrEngine/line_edit_control.h"
#include "xrGame/ui/UICustomEdit.h"
#include "xrGame/ui/UIEditBox.h"
#include "xrGame/ui/UICDkey.h"
}
