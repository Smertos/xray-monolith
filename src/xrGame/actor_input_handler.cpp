#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base22;
import xr.game.base41;
import xr.game.main.leaf11;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "actor_input_handler.h"
#include "Actor.h"
#include "Level.h"
#endif

void CActorInputHandler::reinit()
{
	m_actor = 0;
}


void CActorInputHandler::install()
{
	m_actor = smart_cast<CActor*>(Level().CurrentEntity());
	if (!m_actor)
	{
		m_actor = Actor();
	}
	VERIFY(m_actor);

	m_actor->set_input_external_handler(this);
}

void CActorInputHandler::install(CActor* actor)
{
	m_actor = actor;
	VERIFY(m_actor);
	actor->set_input_external_handler(this);
}

void CActorInputHandler::release()
{
	VERIFY(m_actor);

	m_actor->set_input_external_handler(0);
	m_actor = 0;
}
