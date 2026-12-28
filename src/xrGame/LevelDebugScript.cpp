#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine4;
import xr.game.base16;
import xr.game.base22;
import xr.game.main.leaf5;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "LevelDebugScript.h"
#include "Level.h"
#include "debug_renderer.h"
#endif

void DBG_ScriptSphere::Render()
{
	Level().debug_renderer().draw_ellipse(m_mat, m_color.get(), m_hud);
}

void DBG_ScriptBox::Render()
{
	Level().debug_renderer().draw_obb(m_mat, m_size, m_color.get(), m_hud);
}

void DBG_ScriptLine::Render()
{
	Level().debug_renderer().draw_line(Fidentity, m_point_a, m_point_b, m_color.get(), m_hud);
}
