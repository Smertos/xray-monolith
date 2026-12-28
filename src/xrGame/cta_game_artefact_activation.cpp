////////////////////////////////////////////////////////////////////////////////
//	Module		:	cta_game_artefact.cpp
//	Created		:	19.12.2007
//	Modified	:	19.12.2007
//	Autor		:	Alexander Maniluk
//	Description	:	Artefact object for Capture The Artefact game mode
////////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine13;
import xr.engine6;
import xr.engine7;
import xr.game.base16;
import xr.game.base21;
import xr.game.base22;
import xr.game.base25;
import xr.game.base28;
import xr.game.base41;
import xr.game.common;
import xr.game.main36;
import xr.game.monsters7;
import xr.physics2;
import xr.physics5;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "cta_game_artefact_activation.h"

#include "../xrPhysics/PhysicsShell.h"
#include "PhysicsShellHolder.h"
#include "game_cl_base.h"

#include "../Include/xrRender/Kinematics.h"
#include "../Include/xrRender/KinematicsAnimated.h"

#include "Inventory.h"
#include "Level.h"
#include "ai_object_location.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "../xrPhysics/IPHWorld.h"
#include "restriction_space.h"
#include "../xrEngine/IGame_Persistent.h"
#endif

CtaArtefactActivation::CtaArtefactActivation(CArtefact* af, u32 owner_id) :
	SArtefactActivation(af, owner_id)
{
}

CtaArtefactActivation::~CtaArtefactActivation()
{
}

void CtaArtefactActivation::UpdateActivation()
{
	if (!IsInProgress())
		return;

	VERIFY(!physics_world()->Processing());
	m_cur_state_time += Device.fTimeDelta;
	if (m_cur_state_time >= m_activation_states[int(m_cur_activation_state)].m_time)
	{
		m_cur_activation_state = (EActivationStates)(int)(m_cur_activation_state + 1);

		if (m_cur_activation_state == eMax)
		{
			m_cur_activation_state = eNone;
			//m_af->processing_deactivate			();
			//m_af->DestroyObject();
		}

		m_cur_state_time = 0.0f;
		ChangeEffects();


		if (m_cur_activation_state == eSpawnZone && OnServer())
			SpawnAnomaly();
	}
	UpdateEffects();
}

void CtaArtefactActivation::Load()
{
	inherited::Load();
}

void CtaArtefactActivation::Start()
{
	inherited::Start();
}

void CtaArtefactActivation::Stop()
{
	inherited::Stop();
}

void CtaArtefactActivation::ChangeEffects()
{
	//inherited::ChangeEffects();
}

void CtaArtefactActivation::UpdateEffects()
{
	inherited::UpdateEffects();
}

void CtaArtefactActivation::SpawnAnomaly()
{
	inherited::SpawnAnomaly();
}

void CtaArtefactActivation::PhDataUpdate(float step)
{
	inherited::PhDataUpdate(step);
}
