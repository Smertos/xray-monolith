module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main66;
import std.compat;
export import xr.game.base10;
export import xr.game.base13;
export import xr.game.base28;
export import xr.game.base41;
export import xr.game.base8;
export import xr.xmlparser;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/inventory_upgrade_base.h"
#include "xrGame/inventory_upgrade_base_inline.h"
#include "xrGame/inventory_upgrade.h"
#include "xrGame/inventory_upgrade_manager.h"
#include "xrGame/inventory_upgrade_manager_inline.h"
#include "xrGame/inventory_upgrade_group.h"
#include "xrGame/inventory_upgrade_group_inline.h"
#include "xrGame/inventory_upgrade_inline.h"
#include "xrGame/inventory_upgrade_root.h"
#include "xrGame/inventory_upgrade_root_inline.h"
#include "xrGame/inventory_upgrade_property.h"
#include "xrGame/inventory_upgrade_property_inline.h"
#include "xrGame/ui/UIInvUpgradeProperty.h"
}
