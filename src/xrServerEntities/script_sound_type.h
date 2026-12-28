////////////////////////////////////////////////////////////////////////////
//	Module 		: script_sound_type.h
//	Created 	: 28.06.2004
//  Modified 	: 28.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script sound type
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "ai_sounds.h"
#include "script_export_space.h"
#endif

typedef enum_exporter<ESoundTypes> CScriptSoundType;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CScriptSoundType::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
