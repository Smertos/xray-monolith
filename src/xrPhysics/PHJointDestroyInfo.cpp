#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine16;
import xr.physics11;
import xr.physics13;
import xr.physics6;
import xr.physics9;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#include "PHJointDestroyInfo.h"
#include "PhysicsCommon.h"
#include "MathUtilsOde.h"
#include "console_vars.h"
#endif

CPHJointDestroyInfo::CPHJointDestroyInfo(float break_force, float break_torque)
{
	//m_bone_id=bone_id;
	m_sq_break_force = break_force * break_force;
	m_sq_break_torque = break_torque * break_torque;
	dVectorSetZero(m_joint_feedback.f1);
	dVectorSetZero(m_joint_feedback.f2);
	dVectorSetZero(m_joint_feedback.t1);
	dVectorSetZero(m_joint_feedback.t2);
	m_breaked = false;
}

bool CPHJointDestroyInfo::Update()
{
	dReal sq_breack_force = m_sq_break_force / ph_console::phBreakCommonFactor;
	if (dDOT(m_joint_feedback.f1, m_joint_feedback.f1) > sq_breack_force)
	{
		m_breaked = true;
		return true;
	}
	if (dDOT(m_joint_feedback.f2, m_joint_feedback.f2) > sq_breack_force)
	{
		m_breaked = true;
		return true;
	}
	if (dDOT(m_joint_feedback.t1, m_joint_feedback.t1) > sq_breack_force)
	{
		m_breaked = true;
		return true;
	}
	if (dDOT(m_joint_feedback.t2, m_joint_feedback.t2) > sq_breack_force)
	{
		m_breaked = true;
		return true;
	}
	return false;
}
