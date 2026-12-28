module;
#include "xrModules.h"
export module xr.game.server2;
import std.compat;
export import xr.engine2;
export import xr.game.base17;
export import xr.game.base5;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrServerEntities/script_rtoken_list.h"
#include "xrServerEntities/script_rtoken_list_inline.h"
#include "xrServerEntities/object_factory_space.h"
#include "xrServerEntities/object_item_abstract.h"
#include "xrServerEntities/object_item_abstract_inline.h"
#include "xrServerEntities/object_factory.h"
#include "xrServerEntities/object_factory_inline.h"
#include "xrServerEntities/object_item_script.h"
}
