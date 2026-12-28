module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf5;
import std.compat;
export import xr.engine16;
export import xr.engine3;
export import xr.engine6;
export import xr.game.base25;
export import xr.game.base26;
export import xr.game.base30;
export import xr.game.base41;
export import xr.physics2;
import xr.core;
export extern "C++"
{
#include "xrGame/ScientificOutfit.h"
#include "xrGame/MilitaryOutfit.h"
#include "xrGame/ExoOutfit.h"
#include "xrPhysics/iclimableobject.h"
#include "xrGame/ClimableObject.h"
#include "xrPhysics/IPHStaticGeomShell.h"
#include "xrGame/CarWeapon.h"
#include "xrGame/LevelDebugScript.h"
}
