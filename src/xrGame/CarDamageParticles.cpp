#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine6;
import xr.game.base16;
import xr.game.base2;
import xr.game.base3;
import xr.game.base30;
import xr.game.base32;
import xr.game.base41;
import xr.physics5;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "CarDamageParticles.h"
#endif
#ifdef DEBUG

#include "PHDebug.h"
#endif
#ifndef XR_MODULES
#include "alife_space.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "../Include/xrRender/Kinematics.h"
#include "../xrPhysics/IPHWorld.h"
#endif
//#include "PHWorld.h"
//extern CPHWorld*	ph_world;
void read_bones(IKinematics* K, LPCSTR S, xr_vector<u16>& bones)
{
	string64 S1;
	int count = _GetItemCount(S);
	for (int i = 0; i < count; ++i)
	{
		_GetItem(S, i, S1);

		u16 bone_id = K->LL_BoneID(S1);
		R_ASSERT3(bone_id!=BI_NONE, "wrong bone", S1);
		xr_vector<u16>::iterator iter = std::find(bones.begin(), bones.end(), bone_id);
		R_ASSERT3(iter==bones.end(), "double bone", S1);
		bones.push_back(bone_id);
	}
}

void CCarDamageParticles::Init(CCar* car)
{
	IKinematics* K = smart_cast<IKinematics*>(car->Visual());
	CInifile* ini = K->LL_UserData();
	if (ini->section_exist("damage_particles"))
	{
		m_car_damage_particles1 = ini->r_string("damage_particles", "car_damage_particles1");
		m_car_damage_particles2 = ini->r_string("damage_particles", "car_damage_particles2");
		m_wheels_damage_particles1 = ini->r_string("damage_particles", "wheels_damage_particles1");
		m_wheels_damage_particles2 = ini->r_string("damage_particles", "wheels_damage_particles2");

		read_bones(K, ini->r_string("damage_particles", "particle_bones1"), bones1);
		read_bones(K, ini->r_string("damage_particles", "particle_bones2"), bones2);
	}
}

void CCarDamageParticles::Play1(CCar* car)
{
	if (*m_car_damage_particles1)
	{
		BIDS_I i = bones1.begin(), e = bones1.end();
		for (; e != i; ++i) car->StartParticles(m_car_damage_particles1, *i, Fvector().set(0, 1, 0), car->ID());
	}
}

void CCarDamageParticles::Play2(CCar* car)
{
	VERIFY(!physics_world()->Processing());
	if (*m_car_damage_particles2)
	{
		BIDS_I i = bones2.begin(), e = bones2.end();
		for (; e != i; ++i) car->StartParticles(m_car_damage_particles2, *i, Fvector().set(0, 1, 0), car->ID());
	}
}

/************************************************** added by Ray Twitty (aka Shadows) START **************************************************/
// функции для выключения партиклов дыма
void CCarDamageParticles::Stop1(CCar* car)
{
	if (*m_car_damage_particles1)
	{
		BIDS_I i = bones1.begin(), e = bones1.end();
		for (; e != i; ++i) car->StopParticles(car->ID(), *i, false);
	}
}

void CCarDamageParticles::Stop2(CCar* car)
{
	VERIFY(!physics_world()->Processing());
	if (*m_car_damage_particles2)
	{
		BIDS_I i = bones2.begin(), e = bones2.end();
		for (; e != i; ++i) car->StopParticles(car->ID(), *i, false);
	}
}

/*************************************************** added by Ray Twitty (aka Shadows) END ***************************************************/

void CCarDamageParticles::PlayWheel1(CCar* car, u16 bone_id)
{
	VERIFY(!physics_world()->Processing());
	if (*m_wheels_damage_particles1)car->StartParticles(m_wheels_damage_particles1, bone_id, Fvector().set(0, 1, 0),
	                                                    car->ID());
}

void CCarDamageParticles::PlayWheel2(CCar* car, u16 bone_id)
{
	VERIFY(!physics_world()->Processing());
	if (*m_wheels_damage_particles2)car->StartParticles(m_wheels_damage_particles2, bone_id, Fvector().set(0, 1, 0),
	                                                    car->ID());
}


void CCarDamageParticles::Clear()
{
	bones1.clear();
	bones2.clear();
}
