////////////////////////////////////////////////////////////////////////////
//	Module 		: script_world_state.h
//	Created 	: 19.03.2004
//  Modified 	: 19.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script world state
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "graph_engine_space.h"
#include "script_export_space.h"
#endif

typedef GraphEngineSpace::CWorldState CScriptWorldState;

class CScriptWorldStateWrapper
{
public:
DECLARE_SCRIPT_REGISTER_FUNCTION
};
