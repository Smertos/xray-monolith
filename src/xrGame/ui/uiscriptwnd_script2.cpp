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
//#include "UIListWnd.h"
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

#pragma optimize("s",on)
export_class script_register_ui_window2(export_class&& instance)
{
	return std::move(instance)
		.def("OnKeyboard", &BaseType::OnKeyboardAction, &WrapType::OnKeyboard_static)
		.def("Update", &BaseType::Update, &WrapType::Update_static)
		.def("Dispatch", &BaseType::Dispatch, &WrapType::Dispatch_static);
}
