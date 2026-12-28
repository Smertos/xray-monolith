module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main21;
import std.compat;
export import xr.engine3;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base10;
export import xr.game.base17;
export import xr.game.base26;
export import xr.game.base29;
export import xr.game.base30;
export import xr.game.base41;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/WeaponLR300.h"
#include "xrGame/WeaponBinoculars.h"
#include "xrGame/WeaponShotgun.h"
#include "xrGame/WeaponVintorez.h"
#include "xrGame/weaponBM16.h"
#include "xrGame/WeaponRG6.h"
#include "xrGame/WeaponSSRS.h"
#include "xrGame/WeaponAutomaticShotgun.h"
#include "xrGame/WeaponBinocularsVision.h"
}
