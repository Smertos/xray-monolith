#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf2;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "Dosimeter.h"
#include "UIDosimeter.h"
#endif

void CDosimeter::CreateUI()
{
	R_ASSERT(nullptr == m_ui);
	m_ui = xr_new<CUIDosimeter>();
	ui().construct(this);
}

CUIDosimeter& CDosimeter::ui()
{
	return *((CUIDosimeter*)m_ui);
}

void CDosimeter::render_item_3d_ui()
{
	ui().Draw();

	//	Restore cull mode
	inherited::render_item_3d_ui();
}
