#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.ui.leaf2;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "UICellItemFactory.h"
#include "UICellCustomItems.h"
#endif


CUICellItem* create_cell_item(CInventoryItem* itm)
{
	VERIFY(itm);
	CUICellItem* cell_item;

	CWeaponAmmo* pAmmo = smart_cast<CWeaponAmmo*>(itm);
	CWeapon* pWeapon = smart_cast<CWeapon*>(itm);
	if (pAmmo)
	{
		cell_item = xr_new<CUIAmmoCellItem>(pAmmo);
	}
	else if (pWeapon)
	{
		cell_item = xr_new<CUIWeaponCellItem>(pWeapon);
	}
	else
	{
		cell_item = xr_new<CUIInventoryCellItem>(itm);
	}
	return cell_item;
}
