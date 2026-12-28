////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_data.cpp
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation data
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.ai;
import xr.game.base16;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "stalker_animation_data.h"
#endif

CStalkerAnimationData::CStalkerAnimationData(IKinematicsAnimated* skeleton_animated)
{
	m_part_animations.Load(skeleton_animated, "");
	m_head_animations.Load(skeleton_animated, "");
	m_global_animations.Load(skeleton_animated, "item_");
}
