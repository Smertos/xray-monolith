module;
#include "xrModules.h"
export module xr.game.base27;
import std.compat;
export import xr.engine2;
export import xr.game.base17;
import xr.core;
export extern "C++"
{
#include "xrGame/attachment_owner.h"
#include "xrGame/attachment_owner_inline.h"
#include "xrGame/ini_id_loader.h"
#include "xrGame/ini_table_loader.h"
#include "xrGame/character_community.h"
#include "xrGame/character_rank.h"
#include "xrGame/character_reputation.h"
#include "xrGame/attachable_item.h"
}
