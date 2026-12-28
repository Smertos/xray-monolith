////////////////////////////////////////////////////////////////////////////
//	Module 		: script_render_device_script.cpp
//	Created 	: 28.06.2004
//  Modified 	: 28.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script render device script export
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf8;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_render_device.h"
#endif

using namespace luabind;

bool is_device_paused(CRenderDevice* d)
{
	return !!Device.Paused();
}

void set_device_paused(CRenderDevice* d, bool b)
{
	Device.Pause(b, TRUE, FALSE, "set_device_paused_script");
}

extern ENGINE_API BOOL bShowPauseString;

void set_device_paused_ex(CRenderDevice* d, bool b)
{
	Device.Pause(b, TRUE, TRUE, "set_device_paused_ex_script");
	bShowPauseString = FALSE;
}

extern ENGINE_API BOOL g_appLoaded;

bool is_app_ready()
{
	return !!g_appLoaded;
}

u32 time_global(const CRenderDevice* self)
{
	THROW(self);
	return (self->dwTimeGlobal);
}

u32 time_continual(const CRenderDevice* self)
{
	THROW(self);
	return (self->dwTimeContinual);
}

#define DEVICE_FIELD(member) static_cast<decltype(CRenderDeviceData::member) CRenderDevice::*>(&CRenderDeviceData::member)

#pragma optimize("s",on)
template <>
void CScriptRenderDevice::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CRenderDevice>("render_device")
		.def_readonly("width", DEVICE_FIELD(dwWidth))
		.def_readonly("height", DEVICE_FIELD(dwHeight))
		.def_readonly("time_delta", DEVICE_FIELD(dwTimeDelta))
		.def_readonly("f_time_delta", DEVICE_FIELD(fTimeDelta))
		.def_readonly("cam_pos", DEVICE_FIELD(vCameraPosition))
		.def_readonly("cam_dir", DEVICE_FIELD(vCameraDirection))
		.def_readonly("cam_top", DEVICE_FIELD(vCameraTop))
		.def_readonly("cam_right", DEVICE_FIELD(vCameraRight))
		//			.def_readonly("view",					&CRenderDevice::mView)
		//			.def_readonly("projection",				&CRenderDevice::mProject)
		//			.def_readonly("full_transform",			&CRenderDevice::mFullTransform)
		.def_readonly("fov", DEVICE_FIELD(fFOV))
		.def_readonly("aspect_ratio", DEVICE_FIELD(fASPECT))
		.def("time_global", &time_global)
		.def("time_continual", &time_continual)
		.def_readonly("precache_frame", DEVICE_FIELD(dwPrecacheFrame))
		.def_readonly("frame", DEVICE_FIELD(dwFrame))
		.def("is_paused", &is_device_paused)
		.def("pause", &set_device_paused)
		.def("pause_ex", &set_device_paused_ex),
		def("app_ready", &is_app_ready)
	)];
}

#undef DEVICE_FIELD
