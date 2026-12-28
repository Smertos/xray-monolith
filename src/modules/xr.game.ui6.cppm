module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.ui6;
import std.compat;
export import xr.cdb;
export import xr.engine18;
export import xr.game.base10;
export import xr.game.base17;
export import xr.game.base2;
export import xr.game.base28;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.common4;
export import xr.game.common5;
export import xr.game.ui5;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/ui/UIActorMenu.h"
#include "xrGame/ui/UIActorStateInfo.h"
#include "xrGame/ui/UICharacterInfo.h"
}
