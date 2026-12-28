module;
#include "xrModules.h"
export module xr.game.base8;
import std.compat;
export import xr.game.base9;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/object_type_traits.h"
#include "xrServerEntities/object_comparer.h"
#include "xrServerEntities/object_cloner.h"
#include "xrServerEntities/object_destroyer.h"
#include "xrServerEntities/object_loader.h"
#include "xrServerEntities/object_saver.h"
#include "xrGame/alife_abstract_registry.h"
#include "xrGame/alife_abstract_registry_inline.h"
#include "xrGame/GameTaskDefs.h"
#include "xrGame/map_location_defs.h"
#include "xrGame/actor_statistic_defs.h"
#include "xrServerEntities/object_broker.h"
}
