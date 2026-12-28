#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.ui.leaf;
import xr.game.ui3;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "UIListBoxItemMsgChain.h"
#include "UIScrollView.h"
#endif

bool CUIListBoxItemMsgChain::OnMouseDown(int mouse_btn)
{
	inherited::OnMouseDown(mouse_btn);
	return false;
}
