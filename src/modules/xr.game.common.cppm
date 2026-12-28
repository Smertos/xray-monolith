module;
#include "xrModules.h"
export module xr.game.common;
import std.compat;
export import xr.engine2;
export import xr.engine24;
export import xr.game.base14;
export import xr.game.base17;
export import xr.game.base5;
export import xr.game.base8;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/restriction_space.h"
#include "xrGame/alife_registry_container.h"
#include "xrGame/alife_registry_container_inline.h"
#include "xrGame/ef_storage.h"
}
