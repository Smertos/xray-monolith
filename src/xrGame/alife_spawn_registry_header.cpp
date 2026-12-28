////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_spawn_registry_header.cpp
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife spawn registry header
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.game.base16;
import xr.game.base2;
import xr.game.main.leaf15;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "alife_spawn_registry_header.h"
#include "alife_space.h"
#include "../xrEngine/xrLevel.h"
#endif

CALifeSpawnHeader::~CALifeSpawnHeader()
{
}

void CALifeSpawnHeader::load(IReader& file_stream)
{
	m_version = file_stream.r_u32();
	R_ASSERT2(XRAI_CURRENT_VERSION == m_version, "'game.spawn' version mismatch!");
	file_stream.r(&m_guid, sizeof(m_guid));
	file_stream.r(&m_graph_guid, sizeof(m_graph_guid));
	m_count = file_stream.r_u32();
	m_level_count = file_stream.r_u32();
}
