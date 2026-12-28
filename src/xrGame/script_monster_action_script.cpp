////////////////////////////////////////////////////////////////////////////
//	Module 		: script_monster_action.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script monster action class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base41;
import xr.game.common2;
#endif

#ifndef XR_MODULES
#include "pch_script.h"
#include "script_monster_action.h"
#include "script_game_object.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CScriptMonsterAction::script_register(lua_State* L)
{
	module(L)
	[
		class_<CScriptMonsterAction>("act")
		.enum_("type")
		[(
			value("rest", int(MonsterSpace::eGA_Rest)),
			value("eat", int(MonsterSpace::eGA_Eat)),
			value("attack", int(MonsterSpace::eGA_Attack)),
			value("panic", int(MonsterSpace::eGA_Panic))
		)]

		.def(constructor<>())
		.def(constructor<MonsterSpace::EScriptMonsterGlobalAction>())
		.def(constructor<MonsterSpace::EScriptMonsterGlobalAction, CScriptGameObject*>())
	];
}
