#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base25;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"

#include "PHSoundPlayer.h"
#include "PhysicsShellHolder.h"
#endif

CPHSoundPlayer::CPHSoundPlayer(CPhysicsShellHolder* obj)
{
	m_object = obj;
}

CPHSoundPlayer::~CPHSoundPlayer()
{
	m_sound.stop();
	m_object = NULL;
}

void CPHSoundPlayer::Play(SGameMtlPair* mtl_pair, const Fvector& pos)
{
	if (!m_sound._feedback())
	{
		Fvector vel;
		m_object->PHGetLinearVell(vel);
		if (vel.square_magnitude() > 0.01f)
		{
#ifdef DEBUG
			CLONE_MTL_SOUND_CHECK(m_sound, mtl_pair, CollideSounds);
#endif
			CLONE_MTL_SOUND_DO(m_sound, mtl_pair, CollideSounds);
			m_sound.play_at_pos(smart_cast<CPhysicsShellHolder*>(m_object), pos);
		}
	}
}
