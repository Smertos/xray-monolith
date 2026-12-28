#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf2;
import xr.game.main13;
import xr.game.main16;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "Torch.h"
#include "PDA.h"
#include "SimpleDetector.h"
#include "EliteDetector.h"
#include "AdvancedDetector.h"
#endif

using namespace luabind;

#pragma optimize("s",on)
void CTorch::script_register(lua_State* L)
{
	module(L)
	[(
		class_<CTorch, CGameObject>("CTorch")
			.def(constructor<>()),
		class_<CPda, CGameObject>("CPda")
			.def(constructor<>()),
		class_<CScientificDetector, CGameObject>("CScientificDetector")
			.def(constructor<>()),
		class_<CEliteDetector, CGameObject>("CEliteDetector")
			.def(constructor<>()),
		class_<CAdvancedDetector, CGameObject>("CAdvancedDetector")
			.def(constructor<>()),
		class_<CSimpleDetector, CGameObject>("CSimpleDetector")
			.def(constructor<>())
	)];
}
