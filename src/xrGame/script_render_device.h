////////////////////////////////////////////////////////////////////////////
//	Module 		: script_render_device.h
//	Created 	: 28.06.2004
//  Modified 	: 28.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script render device
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "script_export_space.h"
#endif

typedef class_exporter<CRenderDevice> CScriptRenderDevice;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CScriptRenderDevice::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
