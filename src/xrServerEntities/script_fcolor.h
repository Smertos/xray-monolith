////////////////////////////////////////////////////////////////////////////
//	Module 		: script_fcolor.h
//	Created 	: 28.06.2004
//  Modified 	: 28.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script float color
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "script_export_space.h"
#endif

typedef class_exporter<Fcolor> CScriptFcolor;

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CScriptFcolor::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
