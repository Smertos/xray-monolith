module;
#include "xrModules.h"
export module xr.game.base10;
import std.compat;
export import xr.engine18;
export import xr.engine2;
export import xr.engine8;
export import xr.engine9;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/UIWindow.h"
#include "xrGame/ui/UILanimController.h"
#include "xrGame/ui/UISubLine.h"
#include "xrGame/ui/UILine.h"
#include "xrGame/ui/UILines.h"
#include "xrGame/ui/UIStatic.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<CUIWindow*, xalloc<CUIWindow*>>;
}
#endif
