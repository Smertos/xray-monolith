#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base10;
import xr.game.base16;
import xr.game.base22;
import xr.game.main18;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "UIGameCustom.h"
#include "Level.h"
#include "ui/UIStatic.h"
#endif

using namespace luabind;

CUIGameCustom* get_hud()
{
	return CurrentGameUI();
}

#pragma optimize("s",on)
void CUIGameCustom::script_register(lua_State* L)
{
	module(L)
	[(
		class_<StaticDrawableWrapper>("StaticDrawableWrapper")
		.def_readwrite("m_endTime", &StaticDrawableWrapper::m_endTime)
		.def("wnd", &StaticDrawableWrapper::wnd),

		class_<CUIGameCustom>("CUIGameCustom")
		.def("AddDialogToRender", &CUIGameCustom::AddDialogToRender)
		.def("RemoveDialogToRender", &CUIGameCustom::RemoveDialogToRender)
		.def("AddCustomStatic", &CUIGameCustom::AddCustomStatic)
		.def("RemoveCustomStatic", &CUIGameCustom::RemoveCustomStatic)
		.def("HideActorMenu", &CUIGameCustom::HideActorMenu)
		//Alundaio
		.def("UpdateActorMenu", &CUIGameCustom::UpdateActorMenu)
		.def("CurrentItemAtCell", &CUIGameCustom::CurrentItemAtCell)
		//-Alundaio
		.def("GetWindow", &CUIGameCustom::GetWindow)	//--DSR--
		.def("HidePdaMenu", &CUIGameCustom::HidePdaMenu)
		.def("show_messages", &CUIGameCustom::ShowMessagesWindow)
		.def("hide_messages", &CUIGameCustom::HideMessagesWindow)
		.def("GetCustomStatic", &CUIGameCustom::GetCustomStatic)
		.def("update_fake_indicators", &CUIGameCustom::update_fake_indicators)
		.def("enable_fake_indicators", &CUIGameCustom::enable_fake_indicators),
		def("get_hud", &get_hud)
	)];
}
