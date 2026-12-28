#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.ui.leaf7;
import xr.game.ui11;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "UIMessageBox.h"
#include "UIMessageBoxEx.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CUIMessageBox::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CUIMessageBox, CUIStatic>("CUIMessageBox")
		.def(constructor<>())
		.def("InitMessageBox", &CUIMessageBox::InitMessageBox)
		.def("SetText", &CUIMessageBox::SetText)
		.def("GetHost", &CUIMessageBox::GetHost)
		.def("GetPassword", &CUIMessageBox::GetPassword),

		class_<CUIMessageBoxEx, CUIDialogWnd>("CUIMessageBoxEx")
		.def(constructor<>())
		.def("InitMessageBox", &CUIMessageBoxEx::InitMessageBox)
		.def("SetText", &CUIMessageBoxEx::SetText)
		.def("GetHost", &CUIMessageBoxEx::GetHost)
		.def("GetPassword", &CUIMessageBoxEx::GetPassword)
	)];
}
