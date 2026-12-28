#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base2;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "alife_space.h"
#endif

namespace ALife
{
	xr_token hit_types_token [ ] = {
		{"burn", eHitTypeBurn},
		{"shock", eHitTypeShock},
		{"strike", eHitTypeStrike},
		{"wound", eHitTypeWound},
		{"radiation", eHitTypeRadiation},
		{"telepatic", eHitTypeTelepatic},
		{"fire_wound", eHitTypeFireWound},
		{"chemical_burn", eHitTypeChemicalBurn},
		{"explosion", eHitTypeExplosion},
		{"wound_2", eHitTypeWound_2},
		//	{ "physic_strike",				eHitTypePhysicStrike						},
		{"light_burn", eHitTypeLightBurn},
		{0, 0}
	};
};
