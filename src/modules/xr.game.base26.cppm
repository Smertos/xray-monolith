module;
#include "xrModules.h"
export module xr.game.base26;
import std.compat;
export import xr.cdb;
export import xr.cdb2;
export import xr.engine13;
export import xr.engine2;
export import xr.engine5;
export import xr.engine9;
import xr.core;
export extern "C++"
{
#include "xrGame/GamePersistent.h"
#include "xrPhysics/DamageSource.h"
#include "xrGame/wallmark_manager.h"
#include "xrGame/HudSound.h"
#include "xrGame/first_bullet_controller.h"
}
