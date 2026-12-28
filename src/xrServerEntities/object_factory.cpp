////////////////////////////////////////////////////////////////////////////
//	Module 		: object_factory.cpp
//	Created 	: 27.05.2004
//  Modified 	: 27.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Object factory
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base8;
import xr.game.server2;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "object_factory.h"
#include "object_broker.h"
#endif

CObjectFactory* g_object_factory = 0;

CObjectFactory::CObjectFactory()
{
	m_actual = false;
	register_classes();
}

CObjectFactory::~CObjectFactory()
{
	delete_data(m_clsids);
}

void CObjectFactory::init()
{
	register_script_classes();
}
