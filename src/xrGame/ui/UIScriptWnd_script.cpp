#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine23;
import xr.game.base10;
import xr.game.base11;
import xr.game.base16;
import xr.game.ui.leaf10;
import xr.game.ui11;
import xr.game.ui4;
import xr.game.ui7;
import xr.game.ui9;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#endif

//UI-controls
#ifndef XR_MODULES
#include "UIScriptWnd.h"
#include "UIButton.h"
#include "UIMessageBox.h"
#include "UIPropertiesBox.h"
#include "UICheckButton.h"
#include "UIRadioButton.h"
#include "UIStatic.h"
#include "UIEditBox.h"
#include "UIFrameWindow.h"
#include "UIFrameLineWnd.h"
#include "UIProgressBar.h"
#include "UITabControl.h"

#include "uiscriptwnd_script.h"
#endif

using namespace luabind;

extern export_class script_register_ui_window1(export_class &&);
extern export_class script_register_ui_window2(export_class &&);

#pragma optimize("s",on)
void CUIDialogWndEx::script_register(lua_State* L)
{
	export_class instance("CUIScriptWnd");

	module(L)
	[
		script_register_ui_window2(
			script_register_ui_window1(
				std::move(instance)
			)
		)
		.def("Load", &BaseType::Load)
	];
}

export_class script_register_ui_window1(export_class &&instance)
{
	return std::move(instance)
		.def(constructor<>())

		.def("AddCallback",
		     (void(BaseType::*)(LPCSTR, s16, const ::luabind::functor<void>&, const ::luabind::object&))&BaseType::
		     AddCallback)

		.def("Register", (void (BaseType::*)(CUIWindow*, LPCSTR))&BaseType::Register);
}
