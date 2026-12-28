////////////////////////////////////////////////////////////////////////////
//	Module 		: script_flags.h
//	Created 	: 19.07.2004
//  Modified 	: 19.07.2004
//	Author		: Dmitriy Iassenev
//	Description : Script flags
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "script_export_space.h"
#endif

typedef class_exporter<Flags32> CScriptFlags;

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CScriptFlags::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
