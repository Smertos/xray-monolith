#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine23;
import xr.game.base16;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "UIEditBox.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CUIEditBox::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CUICustomEdit, CUIWindow>("CUICustomEdit")
		.def("SetText", &CUICustomEdit::SetText)
		.def("GetText", &CUICustomEdit::GetText)
		.def("CaptureFocus", &CUICustomEdit::CaptureFocus)
		.def("SetNextFocusCapturer", &CUICustomEdit::SetNextFocusCapturer),

		class_<CUIEditBox, CUICustomEdit>("CUIEditBox")
		.def(constructor<>())
		.def("InitTexture", &CUIEditBox::InitTexture)
	)];
}
