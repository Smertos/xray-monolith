#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine19;
import xr.engine24;
import xr.game.base16;
import xr.game.base19;
import xr.game.base21;
import xr.game.main3;
#endif
#ifndef XR_MODULES
#include "pch_script.h"
#include "ai_space.h"
#include "script_engine.h"
#include "ActorEffector.h"
#include "../xrEngine/ObjectAnimator.h"
#endif

void CAnimatorCamEffectorScriptCB::ProcessIfInvalid(SCamEffectorInfo& info)
{
	if (m_bAbsolutePositioning)
	{
		const Fmatrix& m = m_objectAnimator->XFORM();
		info.d = m.k;
		info.n = m.j;
		info.p = m.c;
		if (m_fov > 0.0f)
			info.fFov = m_fov;
	}
}

BOOL CAnimatorCamEffectorScriptCB::Valid()
{
	BOOL res = inherited::Valid();
	if (!res && cb_name.size())
	{
		::luabind::functor<LPCSTR> fl;
		R_ASSERT(ai().script_engine().functor<LPCSTR>(*cb_name,fl));
		fl();
		cb_name = "";
	}
	return res;
}
