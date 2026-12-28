module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main20;
import std.compat;
export import xr.engine18;
export import xr.game.base10;
export import xr.game.base14;
export import xr.game.base29;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.common5;
export import xr.game.main18;
import xr.core;
export extern "C++"
{
#include "xrGame/WeaponCustomAuto.h"
#include "xrGame/WeaponPistol.h"
#include "xrGame/WeaponHPSA.h"
#include "xrGame/WeaponPM.h"
#include "xrGame/WeaponFORT.h"
#include "xrGame/WeaponWalther.h"
#include "xrGame/WeaponUSP45.h"
#include "xrGame/UIGameSP.h"
#include "xrGame/UIZoneMap.h"
}
