#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine15;
import xr.game.base16;
import xr.game.common10;
import xr.game.monsters;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif
#include "psy_aura.h"
#ifndef XR_MODULES
#include "basemonster/base_monster.h"
#endif

CPsyAura::CPsyAura()
{
	m_object = 0;
	m_radius = 1.f;
}

CPsyAura::~CPsyAura()
{
}

void CPsyAura::schedule_update()
{
	inherited::schedule_update();

	if (is_active())
	{
		feel_touch_update(m_object->Position(), m_radius);
		process_objects_in_aura();
	}
}
