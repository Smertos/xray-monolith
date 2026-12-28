////////////////////////////////////////////////////////////////////////////
//	Module 		: script_reader.h
//	Created 	: 05.10.2004
//  Modified 	: 05.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Script reader
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "script_export_space.h"
#endif

typedef class_exporter<IReader> CScriptReader;

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CScriptReader::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
