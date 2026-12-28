module;
#include "xrModules.h"
export module xr.game.base31;
import std.compat;
export import xr.engine16;
export import xr.engine2;
export import xr.engine5;
export import xr.engine8;
export import xr.game.base18;
export import xr.game.base2;
export import xr.game.base6;
import xr.core;
export extern "C++"
{
#include "xrPhysics/MovementBoxDynamicActivate.h"
#include "xrGame/PHMovementControl.h"
#include "xrGame/HitMarker.h"
#include "xrGame/HUDRecon.h"
#include "xrGame/HUDTarget.h"
#include "xrGame/DamagableItem.h"
}
