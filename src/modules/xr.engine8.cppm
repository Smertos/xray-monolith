module;
#include "xrModules.h"
export module xr.engine8;
import std.compat;
export import xr.engine2;
export import xr.engine9;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/uiabstract.h"
#include "xrGame/ui_base.h"
#include "Include/xrRender/UIRender.h"
#include "xrGame/ui_defs.h"
#include "xrGame/UIStaticItem.h"
}
