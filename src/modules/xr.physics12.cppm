module;
#include "xrModules.h"
#include "macros/ode.h"
export module xr.physics12;
import std.compat;
export import xr.engine16;
export import xr.engine5;
export import xr.game.base15;
export import xr.game.base2;
export import xr.physics10;
export import xr.physics11;
export import xr.physics2;
export import xr.physics6;
export import xr.physics8;
export import xr.physics9;
export import xr.third.ode;
import xr.core;
export extern "C++"
{
#include "xrPhysics/PHValideValues.h"
#include "xrPhysics/PHActivationShape.h"
#include "xrPhysics/SpaceUtils.h"
#include "xrPhysics/PHSimpleCharacter.h"
#include "xrPhysics/PHAICharacter.h"
#include "xrPhysics/PHActorCharacter.h"
#include "xrPhysics/dRayMotions.h"
#include "xrPhysics/params.h"
#include "xrPhysics/ode_include.h"
}
