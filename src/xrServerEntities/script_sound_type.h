////////////////////////////////////////////////////////////////////////////
//	Module 		: script_sound_type.h
//	Created 	: 28.06.2004
//  Modified 	: 28.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script sound type
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai_sounds.h"
#include "script_export_space.h"

typedef enum_exporter<ESoundTypes> CScriptSoundType;
template <>
void CScriptSoundType::script_register(lua_State* L);
