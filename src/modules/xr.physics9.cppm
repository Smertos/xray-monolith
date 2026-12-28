module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics9;
import std.compat;
export import xr.engine16;
export import xr.game.base15;
export import xr.game.base2;
export import xr.physics2;
export import xr.physics4;
export import xr.physics7;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/ph_valid_ode.h"
#include "xrPhysics/PHCharacter.h"
#include "xrPhysics/console_vars.h"
}
