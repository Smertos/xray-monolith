module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.base28;
import std.compat;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base15;
export import xr.game.base17;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base23;
export import xr.game.base27;
export import xr.game.base3;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/attachable_item_inline.h"
#include "xrGame/inventory_item.h"
#include "xrGame/inventory_item_inline.h"
#include "xrGame/Inventory.h"
#include "xrGame/xr_time.h"
#include "xrGame/InventoryBox.h"
#include "xrGame/eatable_item.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<CInventoryItem*, xalloc<CInventoryItem*>>;
}
#endif
